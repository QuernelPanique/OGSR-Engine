// DetailManager.cpp: implementation of the CDetailManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "DetailManager.h"

//--------------------------------------------------- Decompression
constexpr int magic4x4[4][4] = {{0, 14, 3, 13}, {11, 5, 8, 6}, {12, 2, 15, 1}, {7, 9, 4, 10}};

void bwdithermap(int levels, int magic[16][16])
{
    /* Get size of each step */
    const float N = 255.0f / (levels - 1);

    /*
     * Expand 4x4 dither pattern to 16x16.  4x4 leaves obvious patterning,
     * and doesn't give us full intensity range (only 17 sublevels).
     *
     * magicfact is (N - 1)/16 so that we get numbers in the matrix from 0 to
     * N - 1: mod N gives numbers in 0 to N - 1, don't ever want all
     * pixels incremented to the next level (this is reserved for the
     * pixel value with mod N == 0 at the next level).
     */

    const float magicfact = (N - 1) / 16;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 4; k++)
                for (int l = 0; l < 4; l++)
                    magic[4 * k + i][4 * l + j] = (int)(0.5 + magic4x4[i][j] * magicfact + (magic4x4[k][l] / 16.) * magicfact);
}


//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CDetailManager::CDetailManager()
{
    dtFS = nullptr;
    dtSlots = nullptr;

    // KD: variable detail radius
    dm_size = dm_current_size;
    dm_cache_line = dm_current_cache_line;
    dm_cache1_line = dm_current_cache1_line;
    dm_cache_size = dm_current_cache_size;
    dm_fade = dm_current_fade;
    
    cache_level1 = (CacheSlot1**)xr_malloc(dm_cache1_line * sizeof(CacheSlot1*));
    for (u32 i = 0; i < dm_cache1_line; ++i)
    {
        cache_level1[i] = (CacheSlot1*)xr_malloc(dm_cache1_line * sizeof(CacheSlot1));
        for (u32 j = 0; j < dm_cache1_line; ++j)
            new (&(cache_level1[i][j])) CacheSlot1();
    }

    cache = (Slot***)xr_malloc(dm_cache_line * sizeof(Slot**));
    for (u32 i = 0; i < dm_cache_line; ++i)
        cache[i] = (Slot**)xr_malloc(dm_cache_line * sizeof(Slot*));

    cache_pool = (Slot*)xr_malloc(dm_cache_size * sizeof(Slot));
    for (u32 i = 0; i < dm_cache_size; ++i)
        new (&(cache_pool[i])) Slot();
}

CDetailManager::~CDetailManager()
{
    if (awaiter.valid())
        awaiter.wait();
    CloseExactCover();
    if (dtFS)
    {
        FS.r_close(dtFS);
        dtFS = nullptr;
    }

    for (u32 i = 0; i < dm_cache_size; ++i)
        cache_pool[i].~Slot();
    xr_mfree(cache_pool);

    for (u32 i = 0; i < dm_cache_line; ++i)
        xr_mfree(cache[i]);
    xr_mfree(cache);

    for (u32 i = 0; i < dm_cache1_line; ++i)
    {
        for (u32 j = 0; j < dm_cache1_line; ++j)
            cache_level1[i][j].~CacheSlot1();
        xr_mfree(cache_level1[i]);
    }
    xr_mfree(cache_level1);
}

void CDetailManager::Load()
{
    // Open file stream
    if (!FS.exist(fsgame::level, fsgame::level_files::level_details))
    {
        dtFS = nullptr;
        return;
    }

    string_path fn;
    FS.update_path(fn, fsgame::level, fsgame::level_files::level_details);
    dtFS = FS.r_open(fn);

    // Header
    dtFS->r_chunk_safe(0, &dtH, sizeof(dtH));
    R_ASSERT(dtH.version == DETAIL_VERSION);
    const u32 m_count = dtH.object_count;

    // Models
    IReader* m_fs = dtFS->open_chunk(1);
    objects.reserve(m_count);
    for (u32 m_id = 0; m_id < m_count; m_id++)
    {
        CDetail& dt = objects.emplace_back();
        IReader* S = m_fs->open_chunk(m_id);
        dt.Load(S);
        S->close();
    }
    m_fs->close();

    // Get pointer to database (slots)
    IReader* m_slots = dtFS->open_chunk(2);
    dtSlots = (DetailSlot*)m_slots->pointer();
    m_slots->close();

    // OP22: separate per-cell model indices. Leave the stock four palettes intact.
    ground_cover.clear();
    if (IReader* cover = dtFS->open_chunk(detail_ground_cover_chunk))
    {
        const size_t cells = size_t(dtH.size_x) * dtH.size_z;
        if (cover->length() == cells)
        {
            const auto* begin = static_cast<const u8*>(cover->pointer());
            const auto* end = begin + cells;
            const auto valid_id = [this](const u8 id) {
                return id == DetailSlot::ID_Empty ||
                    (id < DetailSlot::ID_Empty && id < objects.size() && objects[id].m_Flags.is(DO_GROUND_COVER));
            };
            if (std::all_of(begin, end, valid_id))
                ground_cover.assign(begin, end);
        }
        cover->close();
        if (ground_cover.empty())
            Msg("! [op22_ground_cover] invalid detail data. Ground cover skipped.");
        else
            Msg("* [op22_ground_cover] %u cells loaded",
                static_cast<u32>(std::count_if(ground_cover.begin(), ground_cover.end(),
                    [](const u8 id) { return id != DetailSlot::ID_Empty; })));
    }

    exact_reader = dtFS->open_chunk(detail_exact_cover_chunk);
    if (exact_reader)
    {
        if (exact_view.open(exact_reader->pointer(), exact_reader->length(), dtH.size_x, dtH.size_z,
                dtH.offs_x, dtH.offs_z, dm_slot_size, objects.size(), [this](u32 id) {
                    return id < objects.size() && objects[id].m_Flags.is(DO_GROUND_COVER);
                }))
        {
            exact_parts.resize(exact_view.model_count);
            for (u32 i=0; i<exact_view.model_count; ++i)
                exact_parts[i].id = exact_view.word(exact_view.models,i);
            Msg("* [op22_ground_cover] exact UV anchors loaded, %u models", exact_view.model_count);
        }
        else
        {
            Msg("! [op22_ground_cover] invalid exact UV data, using legacy cover");
            CloseExactCover();
        }
    }

    // Initialize 'vis' and 'cache'
    m_visibles.resize(objects.size());

    cache_Initialize();

    // Make dither matrix
    bwdithermap(2, dither);
}

void CDetailManager::Unload()
{
    {
        check_lock.lock();

        if (awaiter.valid())
            awaiter.wait();

        async_started = false;

        check_lock.unlock();
    }

    CloseExactCover();
    for (auto& object : objects)
        object.Unload();
    objects.clear();
    ground_cover.clear();

    for (auto& vec : m_visibles)
        vec.clear();

    FS.r_close(dtFS);
    dtFS = nullptr;
}

extern ECORE_API float r_ssaDISCARD;
extern BOOL ps_no_scale_on_fade;
extern float ps_op22_detail_fade_start; // OP22 (29.11 gamma)

static float go_to_target(float& current, const float target)
{
    const float diff = abs(current - target);
    const float r_value = Device.fTimeDelta;
    if (diff - r_value <= 0.f)
    {
        current = target;
        return 0.f;
    }
    return current < target ? r_value : -r_value;
}

void CDetailManager::CloseExactCover()
{
    exact_parts.clear();
    exact_view = {};
    if (exact_reader)
    {
        exact_reader->close();
        exact_reader = nullptr;
    }
}

void CDetailManager::UpdateExactCover(const Fvector& eye)
{
    if (!exact_reader)
        return;

    for (auto& part : exact_parts)
    {
        part.r_items.clear();
        part.items.clear();
    }
    op22::cover::nearby(exact_view, dtH.size_x, dtH.size_z, dtH.offs_x, dtH.offs_z, dm_slot_size,
        eye.x, eye.y, eye.z, [&](size_t cell, const op22::cover::Anchor& a, float fade) {
            auto& part = exact_parts[a.model];
            auto& item = part.items.emplace_back();
            const float cs = _cos(a.yaw), sn = _sin(a.yaw);
            const double tangent_y = double(a.nz)*sn - double(a.nx)*cs;
            const double inverse = 1. / std::hypot(double(a.ny), tangent_y);
            Fvector x{float(a.ny*inverse*cs), float(tangent_y*inverse), float(-a.ny*inverse*sn)};
            Fvector up{a.nx,a.ny,a.nz}, z;
            up.normalize();
            z.crossproduct(x,up);
            x.mul(a.sx*fade);
            up.mul(a.sy*fade);
            z.mul(a.sz*fade);
            item.xform.c.set(a.x,a.y,a.z);
            item.alpha = item.alpha_target = item.scale_calculated = 1.f;
            auto& ds = dtSlots[cell];
            const float hemi = std::clamp(ds.r_qclr(ds.c_hemi,15), .05f, 1.f);
            item.data = {x.x,up.x,z.x,a.x, x.y,up.y,z.y,a.y, x.z,up.z,z.z,a.z,
                hemi,1.f,static_cast<float>(objects[part.id].m_Flags.is(DO_NO_WAVING)),0.f, 0.f,1.f,0.f,0.f};
        });
    // OP22: publish pointers only after all item vectors have stopped growing.
    for (auto& part : exact_parts)
    {
        if (part.items.empty())
            continue;
        for (auto& item : part.items)
            part.r_items.push_back(&item);
        m_visibles[part.id].push_back(&part.r_items);
    }
}

void CDetailManager::UpdateVisibleM()
{
    // сюда можно всунуть многопоток но смысла мало - оно всеравно успевает отработать раньше чем начало рендера

    ZoneScoped;

    // Clean up
    for (auto& vec : m_visibles)
        vec.clear();

    const Fvector& EYE = Device.vCameraPositionSaved;

    CFrustum View;
    View.CreateFromMatrix(Device.mFullTransformSaved, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    const float fade_limit_sqr = dm_fade * dm_fade;
    // OP22 (29.11 gamma): op22_detail_fade_start - доля радиуса, до которой трава полного размера (0 - как было: уменьшение с 1 м).
    const float op22_fade_start = std::max(1.f, std::clamp(ps_op22_detail_fade_start, 0.f, 0.95f) * dm_fade);
    const float fade_start_sqr = op22_fade_start * op22_fade_start;

    const float fade_range = fade_limit_sqr - fade_start_sqr;

    // Initialize 'vis' and 'cache'
    // Collect objects for rendering
    Device.Statistic->RenderDUMP_DT_VIS.Begin();
    for (u32 _mz = 0; _mz < dm_cache1_line; _mz++)
    {
        for (u32 _mx = 0; _mx < dm_cache1_line; _mx++)
        {
            CacheSlot1& MS = cache_level1[_mz][_mx];
            if (MS.empty)
            {
                continue;
            }

            u32 mask = 0xff;
            const u32 res = View.testSphere(MS.vis.sphere.P, MS.vis.sphere.R, mask);
            if (fcvNone == res)
            {
                continue; // invisible-view frustum
            }

            const u32 dwCC = dm_cache1_count * dm_cache1_count;

            for (u32 _i = 0; _i < dwCC; _i++)
            {
                Slot* PS = *MS.slots[_i];
                Slot& S = *PS;

                // if slot empty - continue
                if (S.empty)
                {
                    continue;
                }

                // if upper test = fcvPartial - test inner slots
                if (fcvPartial == res)
                {
                    u32 _mask = mask;
                    const u32 _res = View.testSphere(S.vis.sphere.P, S.vis.sphere.R, _mask);
                    if (fcvNone == _res)
                    {
                        continue; // invisible-view frustum
                    }
                }

                if (!RImplementation.HOM.visible(S.vis))
                {
                    continue; // invisible-occlusion
                }

                // Add to visibility structures
                if (S.has_grass && Device.dwFrame > S.frame)
                {
                    // Calc fade factor	(per slot)
                    const float dist_sqr = EYE.distance_to_sqr(S.vis.sphere.P);
                    if (dist_sqr > fade_limit_sqr)
                    {
                        S.hidden = true;
                        continue;
                    }

                    S.frame = Device.dwFrame + Random.randI(15, 30);

                    const float alpha = (dist_sqr < fade_start_sqr) ? 0.f : (dist_sqr - fade_start_sqr) / fade_range;
                    const float alpha_i = 1.f - alpha;
                    const float dist_sq_rcp = 1.f / dist_sqr;

                    for (u32 part = 0; part < dm_obj_in_slot; ++part)
                    {
                        auto& sp = S.G[part];
                        if (sp.id == DetailSlot::ID_Empty)
                            continue;

                        sp.r_items.clear();

                        float R = objects.at(sp.id).bv_sphere.R;
                        float Rq_drcp = R * R * dist_sq_rcp; // reordered expression for 'ssa' calc

                        for (auto& Item : sp.items)
                        {
                            const float scale = ps_no_scale_on_fade ? (Item.scale_calculated = Item.scale) : (Item.scale_calculated = Item.scale * alpha_i);
                            const float ssa = ps_no_scale_on_fade ? scale : scale * scale * Rq_drcp;

                            const Fmatrix& M = Item.xform;
                            Item.data.data[0] = M._11 * Item.scale_calculated;
                            Item.data.data[1] = M._21 * Item.scale_calculated;
                            Item.data.data[2] = M._31 * Item.scale_calculated;

                            // OP22: высота травы (r__detail_height) - только вертикаль, от земли; ширина та же
                            Item.data.data[4] = M._12 * Item.scale_calculated * ps_r__detail_height;
                            Item.data.data[5] = M._22 * Item.scale_calculated * ps_r__detail_height;
                            Item.data.data[6] = M._32 * Item.scale_calculated * ps_r__detail_height;

                            Item.data.data[8] = M._13 * Item.scale_calculated;
                            Item.data.data[9] = M._23 * Item.scale_calculated;
                            Item.data.data[10] = M._33 * Item.scale_calculated;

                            if (ssa < r_ssaDISCARD)
                            {
                                Item.alpha_target = 0;
                            }
                            else
                            {

                                bool should_add = true;
                                if (!fis_zero(ps_r2_no_details_radius))
                                {
                                    if ((dist_sqr < ps_r2_no_details_radius * ps_r2_no_details_radius))
                                        should_add = false;
                                }

                                if (should_add)
                                {
                                    if (S.hidden)
                                    {
                                        Item.alpha = 0;
                                        S.hidden = false;
                                    }
                                    Item.alpha_target = 1;

                                    sp.r_items.push_back(&Item);
                                }
                            }

                            if (Device.dwPrecacheFrame)
                            {
                                Item.alpha = Item.alpha_target;
                            }
                        }
                    }
                }

                // OP22: cover fades over the last six metres without grass height or SSA.
                auto& cover = S.G[dm_obj_in_slot];
                if (!cover.items.empty())
                {
                    cover.r_items.clear();
                    for (auto& item : cover.items)
                    {
                        constexpr float near_sqr = 16.f * 16.f;
                        constexpr float far_sqr = 22.f * 22.f;
                        const float distance = EYE.distance_to_sqr(item.xform.c);
                        if (distance >= far_sqr)
                            continue;

                        const float fade = std::clamp((far_sqr - distance) / (far_sqr - near_sqr), 0.f, 1.f);
                        const float scale = item.scale_calculated = item.scale * fade;
                        const Fmatrix& m = item.xform;
                        item.data.data[0] = m._11 * scale;
                        item.data.data[1] = m._21 * scale;
                        item.data.data[2] = m._31 * scale;
                        item.data.data[4] = m._12 * scale;
                        item.data.data[5] = m._22 * scale;
                        item.data.data[6] = m._32 * scale;
                        item.data.data[8] = m._13 * scale;
                        item.data.data[9] = m._23 * scale;
                        item.data.data[10] = m._33 * scale;
                        cover.r_items.push_back(&item);
                    }
                }

                for (auto& sp : S.G)
                {
                    if (sp.id == DetailSlot::ID_Empty)
                        continue;

                    if (!sp.r_items.empty())
                    {
                        m_visibles[sp.id].push_back(&sp.r_items);
                    }
                }
            }
        }
    }
    UpdateExactCover(EYE);
    Device.Statistic->RenderDUMP_DT_VIS.End();

    // update alpha. it takes time but still much faster than update during render
    for (auto& vec : m_visibles)
    {
        u32 cnt = 0;

        for (const auto& slot_items : vec)
        {
            for (const auto& instance : *slot_items)
            {
                if (!fsimilar(instance->alpha, instance->alpha_target))
                {
                    instance->alpha += go_to_target(instance->alpha, instance->alpha_target);
                    instance->alpha = std::clamp(instance->alpha, 0.0f, 1.0f);
                }

                instance->data.data[13] = instance->alpha;

                if (instance->alpha > 0.f && instance->scale_calculated > 0.f)
                    cnt++;
            }
        }

        vec.instance_count = cnt;
    }
}

void CDetailManager::Render(CBackend& cmd_list, const bool shadows, light* L)
{
    if (!RImplementation.Details)
        return; // possibly deleted
    if (!dtFS)
        return;
    if (!psDeviceFlags.is(rsDetails))
        return;
    if (CRender::ShouldSkipRender())
        return;

    ZoneScoped;

    {
        check_lock.lock();

        if (awaiter.valid())
            awaiter.wait();

        async_started = false;

        check_lock.unlock();
    }

    if (!shadows)
        Device.Statistic->RenderDUMP_DT_Render.Begin();

    cmd_list.set_CullMode(CULL_NONE);

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_world_old(Fidentity);

    hw_Render(cmd_list, shadows, L);

    cmd_list.set_CullMode(CULL_CCW);

    if (!shadows)
        Device.Statistic->RenderDUMP_DT_Render.End();
}

u32 reset_frame = 0;

void CDetailManager::StartCalculationAsync()
{
    check_lock.lock();

    if (!async_started)
    {
        awaiter = TTAPI->submit([this]() { MT_CALC(); });
        async_started = true;
    }

    check_lock.unlock();
}

void CDetailManager::MT_CALC()
{
    if (reset_frame == Device.dwFrame)
        return;
    if (!RImplementation.Details)
        return; // possibly deleted
    if (!dtFS)
        return;
    if (!psDeviceFlags.is(rsDetails))
        return;
    if (RImplementation.ShouldSkipRender())
        return;

    ZoneScoped;

    if (need_init)
    {
        need_init = false;
        cache_Initialize();
    }

    const Fvector& EYE = Device.vCameraPositionSaved;

    const int s_x = iFloor(EYE.x / dm_slot_size + .5f);
    const int s_z = iFloor(EYE.z / dm_slot_size + .5f);

    Device.Statistic->RenderDUMP_DT_Cache.Begin();
    cache_Update(s_x, s_z, EYE);
    Device.Statistic->RenderDUMP_DT_Cache.End();

    UpdateVisibleM();
}

void CDetailManager::Clear()
{
    //if (ps_ssfx_grass_shadows.x <= 0)
    //    return;

    //for (auto& list : m_visibles)
    //    for (auto& vis : list)
    //        vis.clear();
}
