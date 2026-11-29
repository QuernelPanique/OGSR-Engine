////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "op22_id32.h"

// OP22 (29.11 gamma): дескриптор потока CRT и синхронизация завершения записи.
#include <atomic>
#include <cerrno>
#include <exception>
#include <mutex>
#include <process.h>
#include <utility>
#include <zstd.h>

#include "alife_storage_manager.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_group_registry.h"
#include "alife_registry_container.h"
#include "xrserver.h"
#include "level.h"

#include "../xr_3da/IGame_Persistent.h"

#include "saved_game_wrapper.h"
#include "script_vars_storage.h"
#include "ai_space.h"
#include "script_engine.h"

// OP22: хуки прослойки op22_compat.script (keyvals и очереди ОП живут в g_ScriptVars строкой)
void op22_compat_call(LPCSTR fn)
{
    luabind::functor<void> f;
    if (ai().script_engine().functor(fn, f))
        f();
}

// OP22: движок ОП 2.2 звал из _G колбэки этапов загрузки (_g.after_objs_load_callback создаёт контейнер
// keyvals, Cycle_Task, Treasure... - до регистрации объектов: se_stalker:on_register зовёт Cycle_Task)
void op22_before_register_objects()
{
    op22_compat_call("after_objs_load_callback");
    op22_compat_call("before_onregs_callback");
}

using namespace ALife;

extern string_path g_last_saved_game;

// OP22 (29.11 gamma): 0 оставляет сжатие и запись в потоке сохранения.
int g_op22_save_async = 0;

namespace
{
std::atomic<bool> pending_save_active{false};
std::mutex pending_save_mutex;
}

struct CALifeStorageManager::SaveJob
{
    CALifeStorageManager& owner;
    CMemoryWriter snapshot;
    CLocatorAPI::AtomicSaveFile file;
    string_path name{};
    string_path slot{};
    string_path previous_slot{};
    string_path file_name{};
    Op22SaveTiming timing;
    u32 header[3]{};
    size_t compressed_size{};
    float zstd_ms{};
    float write_ms{};
    float publish_ms{};
    float wait_ms{};
    HANDLE thread{};
    bool has_name{};
    bool update_name{};
    bool written{};

    explicit SaveJob(CALifeStorageManager& owner, Op22SaveTiming timing) : owner(owner), timing(timing) {}

    // OP22 (29.11 gamma): рабочий поток видит только снимок, путь и параметры формата.
    void write()
    {
        CTimer timer;
        timer.Start();
        const size_t capacity = ZSTD_compressBound(header[2]);
        const auto free_data = [](void* data) { xr_free(data); };
        const std::unique_ptr<void, decltype(free_data)> data(xr_malloc(capacity), free_data);
        if (!data)
        {
            zstd_ms = timer.GetElapsed_ms_total();
            Msg("! save failed: cannot allocate compression buffer for '%s'", slot);
            return;
        }
        compressed_size = ZSTD_compress(data.get(), capacity, snapshot.pointer(), header[2], 1);
        zstd_ms = timer.GetElapsed_ms_total();
        snapshot.free();
        // OP22 (28.11 perf): при сбое сжатия сохраняем предыдущий слот и его имя.
        if (ZSTD_isError(compressed_size))
        {
            Msg("! save failed: cannot compress '%s': %s", slot, ZSTD_getErrorName(compressed_size));
            return;
        }

        timer.Start();
        written = CLocatorAPI::w_save_temp(file, file_name, header, sizeof(header), data.get(), compressed_size);
        write_ms = timer.GetElapsed_ms_total();
    }

    static unsigned __stdcall run(void* context)
    {
        auto& job = *static_cast<SaveJob*>(context);
        try
        {
            job.write();
        }
        catch (const std::exception& error)
        {
            Msg("! save failed: background write for '%s': %s", job.slot, error.what());
        }
        return 0;
    }

    // OP22 (29.11 gamma): общий лог фаз для синхронной и фоновой записи, включая ошибки.
    void report(bool saved, bool async = false) const
    {
        Msg("[OP22 save] slot='%s' mode=%s result=%s client_send_ms=%.3f net_save_ms=%.3f world_ms=%.3f before_save_ms=%.3f "
            "script_vars_ms=%.3f zstd_ms=%.3f write_ms=%.3f publish_ms=%.3f wait_ms=%.3f",
            slot, async ? "async" : "sync", saved ? "ok" : "failed", timing.client_send, timing.net_save, timing.world,
            timing.before_save, timing.script_vars, zstd_ms, write_ms, publish_ms, wait_ms);
    }

    // OP22 (29.11 gamma): меняем имя и индекс VFS после успешной атомарной замены.
    void complete(bool async = false)
    {
        bool saved = false;
        if (written)
        {
            CTimer timer;
            timer.Start();
            saved = FS.w_publish_save(file);
            publish_ms = timer.GetElapsed_ms_total();
        }

        if (!saved)
        {
            strcpy_s(owner.m_save_name, previous_slot);
            report(false, async);
            return;
        }

        if (has_name)
            strcpy_s(g_last_saved_game, name);
#ifdef DEBUG
        Msg("* Game %s is successfully saved to file '%s' (%u bytes compressed to %zu)", slot, file_name, header[2], compressed_size + sizeof(u32));
#else // DEBUG
        Msg("* Game %s is successfully saved to file '%s'", slot, file_name);
#endif // DEBUG
        strcpy_s(owner.m_save_name, update_name ? slot : previous_slot);
        report(true, async);
    }
};

std::unique_ptr<CALifeStorageManager::SaveJob> CALifeStorageManager::s_pending_save;

// OP22 (29.11 gamma): между кадрами проверяем готовность без ожидания; на барьерах ждём поток.
void CALifeStorageManager::finish_pending_save(bool wait)
{
    if (!pending_save_active.load(std::memory_order_acquire))
        return;

    std::unique_lock lock(pending_save_mutex, std::defer_lock);
    if (wait)
        lock.lock();
    else if (!lock.try_lock())
        return;
    if (!s_pending_save)
        return;

    CTimer timer;
    timer.Start();
    auto& job = *s_pending_save;
    const DWORD status = WaitForSingleObject(job.thread, wait ? INFINITE : 0);
    if (status == WAIT_TIMEOUT)
        return;
    R_ASSERT(status == WAIT_OBJECT_0);
    if (wait)
        job.wait_ms = timer.GetElapsed_ms_total();

    CloseHandle(job.thread);
    job.complete(true);
    s_pending_save.reset();
    pending_save_active.store(false, std::memory_order_release);
}

CALifeStorageManager::~CALifeStorageManager()
{
    // OP22 (29.11 gamma): запасной барьер до уничтожения владельца снимка.
    finish_pending_save();
}

void CALifeStorageManager::save(LPCSTR save_name, bool update_name, Op22SaveTiming timing)
{
    // OP22 (29.11 gamma): начальный сейв и сейв перехода нужны вызывающему к возврату.
    save_snapshot(save_name, update_name, timing, false);
}

void CALifeStorageManager::save_snapshot(LPCSTR save_name, bool update_name, Op22SaveTiming timing, bool allow_async)
{
    finish_pending_save();
    auto job = std::make_unique<SaveJob>(*this, timing);
    job->has_name = save_name != nullptr;
    job->update_name = update_name;
    strcpy_s(job->previous_slot, m_save_name);
    if (save_name)
    {
        strcpy_s(job->name, save_name);
        strconcat(sizeof(m_save_name), m_save_name, save_name, SAVE_EXTENSION);
    }
    else if (!xr_strlen(m_save_name))
    {
        // OP22 (28.11 perf): отсутствие имени тоже считается ошибкой сохранения.
        Log("! save failed: no file name specified");
        job->report(false);
        return;
    }
    // OP22 (29.11 gamma): порядок сериализации мира и Lua остаётся синхронным.
    CTimer timer;
    auto& stream = job->snapshot;
    timer.Start();
    stream.reserve(4 * 1024 * 1024);
    header().save(stream);
    time_manager().save(stream);
    spawns().save(stream);
    objects().save(stream);
    registry().save(stream);
    job->timing.world = timer.GetElapsed_ms_total();

    timer.Start();
    op22_compat_call("op22_compat.on_before_save");
    job->timing.before_save = timer.GetElapsed_ms_total();
    timer.Start();
    g_ScriptVars.save(stream);
    job->timing.script_vars = timer.GetElapsed_ms_total();

    // OP22 (29.11 gamma): Lua может вызвать вложенный сейв во время сериализации.
    finish_pending_save();
    strcpy_s(job->slot, m_save_name);
    FS.update_path(job->file_name, "$game_saves$", m_save_name);
    job->header[1] = g_op22_alife_id32 ? u32(ALIFE_VERSION) : 10u;
    job->header[2] = static_cast<u32>(stream.tell());

    if (allow_async && Device.OnMainThread() && g_op22_save_async)
    {
        std::scoped_lock lock(pending_save_mutex);
        job->thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, &SaveJob::run, job.get(), 0, nullptr));
        if (job->thread)
        {
            strcpy_s(m_save_name, job->previous_slot);
            s_pending_save = std::move(job);
            pending_save_active.store(true, std::memory_order_release);
            return;
        }
        Msg("! save: cannot start background writer for '%s' (errno %d); writing synchronously", m_save_name, errno);
    }

    job->write();
    job->complete();
}

void CALifeStorageManager::load(void* buffer, const u32& buffer_size, LPCSTR file_name)
{
    IReader source(buffer, buffer_size);
    header().load(source);
    time_manager().load(source);
    spawns().load(source, file_name);

    graph().on_load();
    objects().load(source);

    VERIFY(can_register_objects());
    can_register_objects(false);
    CALifeObjectRegistry::OBJECT_REGISTRY::iterator B = objects().objects().begin();
    CALifeObjectRegistry::OBJECT_REGISTRY::iterator E = objects().objects().end();
    CALifeObjectRegistry::OBJECT_REGISTRY::iterator I;
    for (I = B; I != E; ++I)
    {
        ALife::_OBJECT_ID id = (*I).second->ID;
        (*I).second->ID = server().PerformIDgen(id);
        VERIFY(id == (*I).second->ID);
        register_object((*I).second, false);
    }

    registry().load(source);

    g_ScriptVars.load(source);
    op22_compat_call("op22_compat.on_after_load");

    can_register_objects(true);

    op22_before_register_objects();

    for (I = B; I != E; ++I)
        (*I).second->on_register();
}

bool CALifeStorageManager::load(LPCSTR save_name)
{
    // OP22 (29.11 gamma): ждём публикацию перед открытием файла A-Life.
    finish_pending_save();
    CTimer timer;
    timer.Start();
    string256 save;
    strcpy_s(save, m_save_name);
    if (!save_name)
    {
        if (!xr_strlen(m_save_name))
            R_ASSERT2(false, "There is no file name specified!");
    }
    else
        strconcat(sizeof(m_save_name), m_save_name, save_name, SAVE_EXTENSION);

    strcpy_s(m_loaded_save, sizeof(m_loaded_save) - 1, m_save_name);

    string_path file_name;
    FS.update_path(file_name, "$game_saves$", m_save_name);

    IReader* stream;
    stream = FS.r_open(file_name);
    if (!stream)
    {
        Msg("* Cannot find saved game %s", file_name);
        strcpy_s(m_save_name, save);
        return (false);
    }

    u32 magic{};
    R_ASSERT(CSavedGameWrapper::valid_saved_game(*stream, magic), make_string("%s\nSaved game version mismatch or saved game is corrupted", file_name));

    unload();
    reload(m_section);

    u32 source_count = stream->r_u32();
    void* source_data = xr_malloc(source_count);
    if (magic == 0)
        R_ASSERT(ZSTD_decompress(source_data, source_count, stream->pointer(), stream->length() - 3 * sizeof(u32)) == source_count);
    else
        rtc_decompress(source_data, source_count, stream->pointer(), stream->length() - 3 * sizeof(u32));
    FS.r_close(stream);
    load(source_data, source_count, file_name);
    xr_free(source_data);

    groups().on_after_game_load();

    VERIFY(graph().actor());

    Msg("* Game %s is successfully loaded from file '%s' (%.3fs)", save_name, file_name, timer.GetElapsed_sec());

    return (true);
}

void CALifeStorageManager::save(NET_Packet& net_packet)
{
    // OP22 (29.11 gamma): последовательные сейвы ждут завершения до новых Lua-колбэков.
    finish_pending_save();
    const auto timing = prepare_objects_for_save();

    shared_str game_name;
    net_packet.r_stringZ(game_name);
    save_snapshot(*game_name, !!net_packet.r_u8(), timing, true);
}

Op22SaveTiming CALifeStorageManager::prepare_objects_for_save()
{
    // OP22 (29.11 gamma): замеряем экспорт и net_Save с Lua отдельно.
    Op22SaveTiming timing;
    CTimer timer;
    timer.Start();
    Level().ClientSend();
    timing.client_send = timer.GetElapsed_ms_total();
    timer.Start();
    Level().ClientSave();
    timing.net_save = timer.GetElapsed_ms_total();
    return timing;
}
