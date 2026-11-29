////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <memory>

#include "alife_simulator_base.h"

class NET_Packet;

// OP22 (29.11 gamma): фазы подготовки снимка в игровом потоке, в миллисекундах.
struct Op22SaveTiming
{
    float client_send{};
    float net_save{};
    float world{};
    float before_save{};
    float script_vars{};
};

class CALifeStorageManager : public virtual CALifeSimulatorBase
{
    friend class CALifeUpdatePredicate;

protected:
    typedef CALifeSimulatorBase inherited;

protected:
    string_path m_save_name;
    string_path m_loaded_save;
    LPCSTR m_section;

private:
    // OP22 (29.11 gamma): единственная запись в полёте, привязана к владельцу снимка.
    struct SaveJob;
    static std::unique_ptr<SaveJob> s_pending_save;
    void save_snapshot(LPCSTR save_name, bool update_name, Op22SaveTiming timing, bool allow_async);
    Op22SaveTiming prepare_objects_for_save();
    void load(void* buffer, const u32& buffer_size, LPCSTR file_name);

public:
    IC CALifeStorageManager(xrServer* server, LPCSTR section);
    virtual ~CALifeStorageManager();
    bool load(LPCSTR save_name = 0);
    // OP22 (29.11 gamma): переход уровня передаёт замеры своих колбэков в общий лог сейва.
    void save(LPCSTR save_name = 0, bool update_name = true, Op22SaveTiming timing = {});
    void save(NET_Packet& net_packet);
    static void finish_pending_save(bool wait = true);
    IC LPCSTR save_name(BOOL bLoaded);
};

#include "alife_storage_manager_inline.h"