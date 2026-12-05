#include "stdafx.h"
#include "../../xr_3da/igame_persistent.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/customhud.h"
#include "../../xr_3da/xr_object.h"

#include "../xrRender/QueryHelper.h"

#include "FidelityFX/host/ffx_fsr3.h"

IC bool pred_sp_sort(ISpatial* _1, ISpatial* _2)
{
    const float d1 = _1->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    const float d2 = _2->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    return d1 < d2;
}

constexpr float PUDDLES_RENDER_RANGE_SQR{_sqr(150.f)};
constexpr float BASE_FOV{67.f};

// Aproximate, adjusted by fov, distance from camera to position (For right work when looking though binoculars and scopes)

IC float GetDistFromCamera(const Fvector& from_position)
{
    const float distance = Device.vCameraPosition.distance_to(from_position);
    const float fov_K = BASE_FOV / Device.fFOV;
    const float adjusted_distane = distance / fov_K;

    return adjusted_distane;
}

bool CRender::InFieldOfViewR(Fvector pos, float max_dist, bool check_direction)
{
    const float dist = GetDistFromCamera(pos);

    if (dist > max_dist)
        return false;

    //if (check_direction)
    //{
    //    Fvector toObject;
    //    toObject.sub(pos, Device.vCameraPosition);
    //    toObject.normalize();

    //    const Fvector cameraDirection = Device.vCameraDirection;
    //    const float dotProduct = cameraDirection.dotproduct(toObject);
    //    if (dotProduct < 0 && dist > 2)
    //        return false;
    //}

    return true;
}

bool RESET_SECTORS_HACK{}; //После загрузки сейва на той же локе, пока не двинешься с места, сектор не хочет меняться

void CRender::main_pass_static(R_dsgraph_structure& dsgraph, bool multifrustum)
{
    ZoneScoped;

    bool sectors_added = false;
    size_t root_entries = 0; // OP22 (29.11 gamma): число входов в корни для сравнения двух путей.

    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_SECTORS))
    {
        // Detect camera-sector
        if (RESET_SECTORS_HACK || !Device.vCameraPositionSaved.similar(Device.vCameraPosition, EPS_L))
        {
            //if (RESET_SECTORS_HACK)
            //    Msg("~~Reset sectors after game load!");
            RESET_SECTORS_HACK = false;

            const auto sector_id = detect_sector(main_xrc, Device.vCameraPosition);
            if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
            {
                if (sector_id != last_sector_id)
                {
                    g_pGamePersistent->OnSectorChanged(sector_id);

                    MsgDbg("~ Actor Sector changed! id=%d", sector_id);
                }

                last_sector_id = sector_id;
            }
            else
                MsgDbg("! detect_sector return INVALID_SECTOR_ID!");
        }

        // Save and build new frustum, disable HOM
        if (rmPortals)
        {
            // Check if camera is too near to some portal - if so force DualRender
            constexpr float eps = 1.f;

            Fvector box_radius;
            box_radius.set(eps, eps, eps);

            main_xrc.box_query(CDB::OPT_FULL_TEST, rmPortals, Device.vCameraPosition, box_radius);
            if (main_xrc.r_count() > 0)
            {
                MsgDbg("~ Enable dual render.");

                for (size_t K = 0; K < main_xrc.r_count(); K++)
                {
                    const int id = main_xrc.r_begin()[K].id;
                    const size_t portal_id = rmPortals->get_tris()[id].dummy;

                    CPortal* pPortal = dsgraph.sector_portals_structure.Portals[portal_id];
                    pPortal->bDualRender = TRUE; // this should be set on each frame as PortalTraverser will reset it
                }
            }
        }

        // Calculate sector(s) and their objects
        if (last_sector_id != IRender_Sector::INVALID_SECTOR_ID
            && last_sector_id != largest_sector_id)
        {
            constexpr int options = CPortalTraverser::VQ_HOM + CPortalTraverser::VQ_SSA + CPortalTraverser::VQ_FADE;

            // Traverse sector/portal structure
            CSector* root_sector = dsgraph.sector_portals_structure.Sectors.at(last_sector_id);
            dsgraph.PortalTraverser.traverse(root_sector, ViewBase, Device.vCameraPosition, Device.mFullTransform, options);

            xr_vector<CSector*>& sectors = dsgraph.PortalTraverser.r_sectors;

            static size_t cnt = 0;
            if (cnt != sectors.size())
            {
                MsgDbg("~ PortalTraverser Sector cnt changed = %d", cnt);
                cnt = sectors.size();
            }

            if (!sectors.empty())
            {
                // Determine visibility for static geometry hierrarhy
                for (const auto& r_sector : sectors)
                {
                    dxRender_Visual* root = r_sector->root();
                    const auto& frustums = r_sector->r_frustums;
                    // OP22 (29.11 gamma): объединяем только спуск внутри сектора, по образцу xray-monolith (themrdemonized).
                    if (multifrustum && frustums.size() > 1)
                    {
                        ++root_entries;
                        dsgraph.add_static_multifrustum(root, frustums);
                    }
                    else
                    {
                        root_entries += frustums.size();
                        for (const auto& view : frustums)
                            dsgraph.add_static(root, view, view.getMask());
                    }
                }

                sectors_added = true;
            }
        }
    }

    if (!sectors_added)
    {
        root_entries = dsgraph.sector_portals_structure.Sectors.size(); // OP22 (29.11 gamma): учитываем запасной обход.
        for (const auto& r_sector : dsgraph.sector_portals_structure.Sectors)
        {
            dsgraph.add_static(r_sector->root(), ViewBase, ViewBase.getMask());
        }
    }
    dsgraph.op22_static_root_entries = root_entries; // OP22 (29.11 gamma): результат фонового расчёта.
}

void CRender::main_pass_dynamic(R_dsgraph_structure& dsgraph, bool fill_lights)
{
    ZoneScoped;

    // Calculate sector(s) and their objects

    // Traverse object database
    g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, ViewBase);

    // (almost) Exact sorting order (front-to-back)
    std::sort(lstRenderables.begin(), lstRenderables.end(), pred_sp_sort);

    // Determine visibility for dynamic part of scene
    if (dsgraph.phase == PHASE_NORMAL)
    {
        // update light-vis for current entity / actor
        CObject* O = g_pGameLevel->CurrentViewEntity();
        if (O && !O->getDestroy())
        {
            if (CROS_impl* R = smart_cast<CROS_impl*>(O->ROS()))
                R->update(O);
        }

        if (!lstRenderables.empty())
        {
            uLastLTRACK++;

            u32 uID_LTRACK = uLastLTRACK % lstRenderables.size();

            // track lighting environment
            if (IRenderable* renderable = lstRenderables[uID_LTRACK]->dcast_Renderable())
            {
                // track lighting environment
                if (CROS_impl* T = smart_cast<CROS_impl*>(renderable->renderable_ROS()))
                    T->update(renderable);
            }
        }
    }

    // ждем обновление сектора тут же
    update_sectors_awaiter.wait();

    // Traverse frustums
    for (auto spatial : lstRenderables)
    {
        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        if ((spatial->spatial.type & STYPE_RENDERABLE) && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_DYNAMIC))
        {
            // renderable
            IRenderable* renderable = spatial->dcast_Renderable();
            R_ASSERT(renderable);

            // Occlusion
            //	casting is faster then using getVis method
            vis_data& v_orig = renderable->renderable.visual->getVisData();
            vis_data v_copy = v_orig;
            v_copy.box.xform(renderable->renderable.xform);
            BOOL bVisible = HOM.visible(v_copy);
            v_orig.hom_frame = v_copy.hom_frame;
            v_orig.hom_tested = v_copy.hom_tested;
            if (!bVisible)
                continue; // exit loop on frustums

            if (!renderable->renderable.visual->ignore_optimization)
            {
                Fvector pos;
                renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);
                const float distance = Device.vCameraPosition.distance_to(pos);

                if (dsgraph.PortalTraverser.frame() == Device.dwFrame && distance > 15.f)
                {
                    auto* sector = dsgraph.sector_portals_structure.Sectors[sector_id];

                    if (dsgraph.PortalTraverser.marker() != sector->r_marker)
                        continue; // inactive (untouched) sector
                }

                if (!InFieldOfViewR(pos, ps_r__opt_dist, true))
                    continue;
            }

            //for (auto& view : sector->r_frustums)
            {
                //if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                //    continue;

                // Rendering
                renderable->renderable_Render(dsgraph.context_id, renderable);

                //break; // exit loop on frustums
            }
        }
    }

    if (g_pGameLevel && g_hud)
    {
        if (dsgraph.phase == PHASE_NORMAL)
        {
            g_hud->Render_MAIN(dsgraph.context_id);
        }
    }
}

void CRender::Render()
{
    ZoneScoped;

    TracyD3D11Zone(HW.profiler_ctx, "Render");

    auto& dsgraph = get_imm_context();
    auto& cmd_list = dsgraph.cmd_list;
    stats.op22_static_root_entries = 0; // OP22 (29.11 gamma): при пропуске кадра корни не рисуются.

    PIX_EVENT(CRender_Render);

    // OP22 (03.12 scope3d all) Clear UI acceptance even on skipped renders and repeated viewport renders.
    Device.op22_scope3d_submit_frame = u32(-1);
    Device.op22_scope3d_hides_2d = false;

    Target->BeginTemporalUpscaleInput();
    Target->u_setrt(cmd_list, Target->GetRenderWidth(), Target->GetRenderHeight(), nullptr, nullptr, nullptr, nullptr);
    rmNormal(cmd_list);

    if (ShouldSkipRender())
    {
        Target->ResetTemporalHistory();
        Target->EndTemporalUpscaleInput();
        Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
        rmNormal(cmd_list);
        return;
    }

    if (m_bFirstFrameAfterReset)
    {
        m_bFirstFrameAfterReset = false;
        Target->EndTemporalUpscaleInput();
        Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
        rmNormal(cmd_list);
        return;
    }

    op22_gpu_frame_begin(); // OP22: замер фаз кадра (op22_gpu_stats) - после выходов на кадрах без отрисовки

    constexpr float temporalCameraCutDistance = 5.f;
    constexpr float temporalCameraCutDirectionDot = 0.25f;
    if (Device.vCameraPosition.distance_to_sqr(Device.vCameraPositionSaved) > _sqr(temporalCameraCutDistance) ||
        Device.vCameraDirection.dotproduct(Device.vCameraDirectionSaved) < temporalCameraCutDirectionDot)
    {
        Target->ResetTemporalHistory();
    }

    if (ps_r_pp_aa_mode == DLSS || ps_r_pp_aa_mode == FSR3 || ps_r_pp_aa_mode == TAA || ps_r2_ls_flags.test(R2FLAG_DBG_TAA_JITTER_ENABLE))
    {
        const u32 renderWidth = Target->GetRenderWidth();
        const u32 renderHeight = Target->GetRenderHeight();
        auto jitterPhaseCount = ffxFsr3UpscalerGetJitterPhaseCount(static_cast<int32_t>(renderWidth), static_cast<int32_t>(Target->GetDisplayWidth()));
        ffxFsr3UpscalerGetJitterOffset(&ps_r_taa_jitter_full.x, &ps_r_taa_jitter_full.y, Device.dwFrame, jitterPhaseCount);

        ps_r_taa_jitter.x = 2.0f * ps_r_taa_jitter_full.x / renderWidth;
        ps_r_taa_jitter.y = -2.0f * ps_r_taa_jitter_full.y / renderHeight;
        ps_r_taa_jitter.z = static_cast<float>(Device.dwFrame % jitterPhaseCount) / static_cast<float>(jitterPhaseCount) + EPS;
    }
    else
    {
        ps_r_taa_jitter.set(0.f, 0.f, -1.f);
        ps_r_taa_jitter_full.set(0.f, 0.f);
    }

    {
        PIX_EVENT(SKY_RENDER);

        cmd_list.ClearZB(Target->get_base_zb(), 1.0f, 0);

        const Fcolor color{}; // black

        cmd_list.ClearRT(Target->rt_Generic_0->pRT, color);
        cmd_list.ClearRT(Target->rt_Velocity->pRT, color);

        Target->u_setrt(cmd_list, Target->rt_Generic_0, Target->rt_Velocity, nullptr, nullptr, Target->rt_Base_Depth->pZRT[cmd_list.context_id]);

        cmd_list.set_CullMode(CULL_NONE);
        cmd_list.set_Stencil(FALSE);

        g_pGamePersistent->Environment().RenderSky(cmd_list);
    }

    const Fcolor& sun_color = smart_cast<light*>(Lights.sun_adapted._get())->color;
    const BOOL bSUN = ps_r2_ls_flags.test(R2FLAG_SUN) && (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS);

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_world_old(Fidentity);

    // Main calc start
    // r_main.sync();
    // Main calc end

    Target->phase_scene_prepare();

    {
        PIX_EVENT(DEFER_PART0_SPLIT);

        r_main.ensure_calculate_static();
        r_main.wait_static();
        stats.op22_static_root_entries = dsgraph.op22_static_root_entries; // OP22 (29.11 gamma): чтение после ожидания задачи.

        r_main.calculate_dynamic();

        Target->phase_scene_begin(cmd_list);
        dsgraph.r_dsgraph_render_graph_static(0);

        r_main.wait_dynamic();

        dsgraph.r_dsgraph_render_graph_dynamic(0);
    }

    // wait light export
    light_waiter.wait();

    const light_Package& LP_normal = Lights.package;

    {
        PIX_EVENT(DEFER_TEST_LIGHT_VIS);

        //******* Occlusion testing of volume-limited light-sources
        Target->phase_occq(cmd_list);

        // stats
        stats.l_shadowed = LP_normal.v_shadowed.size();
        stats.l_unshadowed = LP_normal.v_point.size() + LP_normal.v_spot.size();
        stats.l_total = stats.l_shadowed + stats.l_unshadowed;

        // perform tests
        LP_normal.vis_prepare(cmd_list);
    }

    // OP22 (01.12 upstream): копируем ресурс глубины напрямую, сохраняя условия пропуска OP22.
    auto copy_scene_depth = [&](const ref_rt& dest) {
        HW.get_context(cmd_list.context_id)->CopyResource(dest->pSurface, Target->rt_Base_Depth->pSurface);
    };

    //******* Main render :: PART-1 (second)
    {
        PIX_EVENT(DEFER_PART1_SPLIT);

        // level
        Target->phase_scene_begin(cmd_list);
        dsgraph.r_dsgraph_render_lods();
        if (Details)
            Details->Render(cmd_list);
        {
            // OP22 (03.12 scope3d all) Reset on coverage transitions and when a different weapon owns the mask.
            const bool had_scope3d = Device.op22_scope3d_frame != u32(-1) && Device.dwFrame - Device.op22_scope3d_frame == 1;
            const bool scope3d = Target->phase_op22_scope3d_hud(dsgraph); // OP22 (03.12 scope3d all) Checks this frame's HUD submission.
            const bool owner_changed = scope3d && Device.op22_scope3d_owner != Target->m_op22_scope3d_history_owner;
            if (scope3d != had_scope3d || owner_changed)
                Target->ResetTemporalHistory();
            if (scope3d)
                Target->m_op22_scope3d_history_owner = Device.op22_scope3d_owner;
            if (Device.op22_scope3d_hides_2d)
                Device.op22_scope2d.w = 0.f;
            // OP22 (29.11 gamma): после wait_dynamic очередь глубины линз уже готова. Копируем по образцу xray-monolith (themrdemonized).
            if (!scope3d && (!ps_op22_scope_depth_lazy || !dsgraph.mapScopeHUD.empty())) // OP22 (02.12 scope3d)
            {
                PIX_EVENT(copy_zbuffer_scope);
                copy_scene_depth(Target->rt_tempzb);
            }
            if (!scope3d)
            {
                // OP22 (03.12 scope3d all) A rejected mask submission still draws the ordinary lens material.
                for (const auto& lens : dsgraph.mapOp22Scope3DLens)
                {
                    auto glass = lens.second;
                    glass.se = glass.pVisual->shader->E[0]._get();
                    if (glass.se)
                        dsgraph.mapHUD.insert_anyway(lens.first, glass);
                }
                dsgraph.mapOp22Scope3DLens.clear();
                dsgraph.r_dsgraph_render_hud();
            }
            // OP22 (28.11 perf): глубину до отрисовки оптики читает только активный проход DOF.
            if (!ps_op22_skip_unused_dof_copy || Target->needs_dof())
            {
                PIX_EVENT(copy_zbuffer_scope_depth);
                copy_scene_depth(Target->rt_tempzb_dof);
            }
            dsgraph.r_dsgraph_render_hud_scope_depth();
        }
    }

    {
        PIX_EVENT(copy_zbuffer);
        copy_scene_depth(Target->rt_zbuffer);
    }

    op22_gpu_mark("gbuffer"); // OP22: небо, геометрия, трава

    // Wall marks
    if (Wallmarks)
    {
        PIX_EVENT(DEFER_WALLMARKS);

        Target->phase_wallmarks(cmd_list);
        Wallmarks->Render(); // wallmarks has priority as normal geometry
    }

    {
        //	TODO: DX10: Implement DX10 rain.
        PIX_EVENT(DEFER_RAIN);
        r_rain.sync();
    }

    op22_gpu_mark("wallmarks_rain");

    // OP22 (SSS 23): экранные тени солнца проходом - до накопления солнца (r_sun.sync -> accum_direct_cascade)
    if (o.ssfx_sss && bSUN)
        Target->phase_ssfx_sss(cmd_list);
    op22_gpu_mark("sss_sun");
    // OP22 (SSS 23): экранные тени ламп - до накопления ламп (render_lights)
    if (o.ssfx_sss_ext)
        Target->phase_ssfx_sss_ext(cmd_list, Lights.package);
    op22_gpu_mark("sss_lamps");
    // OP22 (06.12): AO SSS 23 до накопления солнца и ламп - освещение ламп и фонарика (accum_base.ps слоя) затеняется
    // картой AO с силой op22_ao_lamps. AO читает только позиции, векторы движения и свою историю, поэтому от света не
    // зависит; rt_ssfx_temp до сведения больше никто не пишет. op22_ao_early 0 - AO, как раньше, в phase_combine.
    if (ps_op22_ao_early)
        Target->op22_ssfx_ao_early(cmd_list);
    op22_gpu_mark("ao_early");

    // Directional light - fucking sun
    if (bSUN)
    {
        PIX_EVENT(DEFER_SUN);
        stats.l_visible++;
        {
            r_sun.sync();
        }
        Target->accum_direct_blend(cmd_list);
    }
    op22_gpu_mark("sun");

    {
        PIX_EVENT(DEFER_SELF_ILLUM);
        Target->phase_accumulator(cmd_list);

        // Render emissive geometry, stencil - write 0x0 at pixel pos
        cmd_list.set_xform_project(Device.mProject);
        cmd_list.set_xform_view(Device.mView);

        // Stencil - write 0x1 at pixel pos -
        cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0xff, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);

        cmd_list.set_CullMode(CULL_CCW);
        cmd_list.set_ColorWriteEnable();

        if (ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM))
        {
            dsgraph.r_dsgraph_render_emissive(false);

            // Render Emissive on `rt_ssfx_bloom_emissive`
            cmd_list.ClearRT(Target->rt_ssfx_bloom_emissive->pRT, {}); // black
            Target->u_setrt(cmd_list, Target->rt_ssfx_bloom_emissive, nullptr, nullptr, nullptr, Target->rt_Base_Depth->pZRT[cmd_list.context_id]);
            dsgraph.r_dsgraph_render_emissive(true);
        }
        else
        {
            dsgraph.r_dsgraph_render_emissive(true);
        }
    }
    op22_gpu_mark("emissive"); // OP22 (28.11): подфазы бывшего emissive_lamps_beams

    // Update incremental shadowmap-visibility solver
    if (!Lights_LastFrame.empty() && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_SMAPVIS))
    {
        ZoneScopedN("Lights_LastFrame/flushoccq");

        PIX_EVENT(DEFER_FLUSH_OCCLUSION);
        for (const auto& it : Lights_LastFrame)
        {
            if (nullptr == it)
                continue;
            // try
            //{
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
                it->svis[id].flush();
            /*}
            catch (...)
            {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }*/
        }
        Lights_LastFrame.clear();
    }

    // Lighting
    {
        PIX_EVENT(DEFER_LIGHT);

        light_Package LP_normal_copy = LP_normal;

        //LP_normal_copy.vis_update();
        LP_normal_copy.sort();

        Target->phase_accumulator(cmd_list); // init accum here
        render_lights(LP_normal_copy);
    }
    op22_gpu_mark("lamps_rest"); // OP22 (28.11): до 3.275 весь блок - emissive_lamps_beams (= emissive + lamp_* + lamps_rest)

    // Postprocess
    {
        PIX_EVENT(DEFER_COMBINE);
        Target->phase_combine(cmd_list); // calls CRender::render_forward()
    }
    op22_gpu_frame_end();

    if (Details)
        Details->Clear();

    // wait occ results for next frame lights
    LP_normal.vis_update();

    // OP22 (28.11 perf): очередь искажений проверяем после сведения, когда её уже отрисовали.
    VERIFY(!o.distortion_enabled || dsgraph.mapDistort.empty());
}


// ---------------------------------------------------------------------------------------------------------------------
// OP22: замер фаз кадра на видеокарте (op22_gpu_stats 1). Метки TIMESTAMP на главном контексте, кадр в рамке
// TIMESTAMP_DISJOINT; результат читается через OP22_GPU_FRAMES кадров без ожидания (не готово - кадр пропускается).
// Раз в 5 с в лог: среднее мс каждой фазы (от прошлой метки до этой), всего на видеокарте, кадр процессора.
namespace
{
constexpr int OP22_GPU_FRAMES = 4;
constexpr int OP22_GPU_MARKS = 128; // OP22 (28.11): было 32/40; метки в циклах по лампам (суммируются по имени)
struct op22_gpu_frame_t
{
    ID3D11Query* disjoint{};
    ID3D11Query* ts[OP22_GPU_MARKS]{};
    LPCSTR name[OP22_GPU_MARKS]{};
    int count{};
    bool used{};
};
op22_gpu_frame_t op22_gpu_fr[OP22_GPU_FRAMES];
int op22_gpu_cur{};
bool op22_gpu_ready{}, op22_gpu_active{};
double op22_gpu_acc[OP22_GPU_MARKS]{};
LPCSTR op22_gpu_names[OP22_GPU_MARKS]{};
int op22_gpu_nacc{};
u32 op22_gpu_frames{}, op22_gpu_cpu_frames{};
double op22_gpu_total{}, op22_gpu_cpu{};
u32 op22_gpu_last_print{};
double op22_gpu_cnt[9]{}; // OP22 (28.11): суммы счётчиков ламп (0-4) и вызовов отрисовки (5-8)

bool op22_gpu_init()
{
    if (op22_gpu_ready)
        return true;
    for (auto& f : op22_gpu_fr)
    {
        D3D11_QUERY_DESC desc{};
        desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        if (FAILED(HW.pDevice->CreateQuery(&desc, &f.disjoint)))
        {
            // OP22 (28.11 perf): при отказе освобождаем весь уже созданный набор.
            op22_gpu_release_queries();
            return false;
        }
        desc.Query = D3D11_QUERY_TIMESTAMP;
        for (auto& q : f.ts)
            if (FAILED(HW.pDevice->CreateQuery(&desc, &q)))
            {
                op22_gpu_release_queries(); // OP22 (28.11 perf): следующая попытка начнётся с пустых указателей.
                return false;
            }
    }
    op22_gpu_ready = true;
    return true;
}

void op22_gpu_collect(op22_gpu_frame_t& f)
{
    auto* ctx = HW.get_context(CHW::IMM_CTX_ID);
    f.used = false;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
    if (ctx->GetData(f.disjoint, &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || dj.Disjoint || !dj.Frequency)
        return;
    UINT64 t[OP22_GPU_MARKS]{};
    for (int i = 0; i < f.count; i++)
        if (ctx->GetData(f.ts[i], &t[i], sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            return;
    const double k = 1000.0 / double(dj.Frequency);
    // OP22 (28.11): сумма по имени метки (метка в цикле по лампам - одна строка, число меток в кадре может меняться)
    for (int i = 1; i < f.count; i++)
    {
        int j = 1;
        while (j < op22_gpu_nacc && xr_strcmp(op22_gpu_names[j], f.name[i]) != 0)
            j++;
        if (j >= OP22_GPU_MARKS)
            continue;
        if (j >= op22_gpu_nacc)
        {
            op22_gpu_names[j] = f.name[i];
            op22_gpu_nacc = j + 1;
        }
        op22_gpu_acc[j] += double(t[i] - t[i - 1]) * k;
    }
    op22_gpu_total += double(t[f.count - 1] - t[0]) * k;
    op22_gpu_frames++;
}
} // namespace

// OP22 (28.11 perf): освобождаем запросы и забываем отсчёты уничтоженного устройства.
void op22_gpu_release_queries()
{
    for (auto& f : op22_gpu_fr)
    {
        _RELEASE(f.disjoint);
        for (auto& q : f.ts)
            _RELEASE(q);
        f = {};
    }
    op22_gpu_ready = op22_gpu_active = false;
    op22_gpu_cur = op22_gpu_nacc = 0;
    op22_gpu_frames = op22_gpu_cpu_frames = op22_gpu_last_print = 0;
    op22_gpu_total = op22_gpu_cpu = 0.0;
    std::fill(std::begin(op22_gpu_cnt), std::end(op22_gpu_cnt), 0.0);
    std::fill(std::begin(op22_gpu_acc), std::end(op22_gpu_acc), 0.0);
}

void op22_gpu_frame_begin()
{
    op22_gpu_active = false;
    if (!ps_op22_gpu_stats || !op22_gpu_init())
        return;

    op22_gpu_cpu += Device.fTimeDelta * 1000.0;
    op22_gpu_cpu_frames++;

    // самый старый кадр - прочитать
    auto& f = op22_gpu_fr[op22_gpu_cur];
    if (f.used)
        op22_gpu_collect(f);

    if (Device.dwTimeGlobal - op22_gpu_last_print >= 5000 && op22_gpu_frames > 0)
    {
        string4096 line{};
        int pos = sprintf_s(line, "[OP22 gpu] frames %u: GPU %.2f ms, CPU frame %.2f ms (%.0f FPS) |", op22_gpu_frames,
                            op22_gpu_total / op22_gpu_frames, op22_gpu_cpu / std::max(1u, op22_gpu_cpu_frames),
                            1000.0 / std::max(0.001, op22_gpu_cpu / std::max(1u, op22_gpu_cpu_frames)));
        for (int i = 1; i < op22_gpu_nacc && pos > 0 && pos < int(sizeof(line)) - 64; i++)
        {
            const double ms = op22_gpu_acc[i] / op22_gpu_frames;
            if (ms >= 0.05)
                pos += sprintf_s(line + pos, sizeof(line) - pos, " %s %.2f", op22_gpu_names[i] ? op22_gpu_names[i] : "?", ms);
        }
        if (pos > 0 && pos < int(sizeof(line)) - 96)
        {
            const double nf = std::max(1u, op22_gpu_cpu_frames);
            pos += sprintf_s(line + pos, sizeof(line) - pos, " | lamps shadowed %.1f (smap %.0fk) own_vol_flag %.1f point %.1f spot %.1f", op22_gpu_cnt[0] / nf,
                      op22_gpu_cnt[1] / nf, op22_gpu_cnt[2] / nf, op22_gpu_cnt[3] / nf, op22_gpu_cnt[4] / nf);
            if (pos > 0 && pos < int(sizeof(line)) - 96)
                sprintf_s(line + pos, sizeof(line) - pos, " | draws to_gbuffer %.0f (%.0fk tris) frame %.0f (%.0fk tris)", op22_gpu_cnt[5] / nf,
                          op22_gpu_cnt[6] / nf, op22_gpu_cnt[7] / nf, op22_gpu_cnt[8] / nf);
        }
        Msg("%s", line);
        std::fill(std::begin(op22_gpu_cnt), std::end(op22_gpu_cnt), 0.0);
        std::fill(std::begin(op22_gpu_acc), std::end(op22_gpu_acc), 0.0);
        op22_gpu_frames = op22_gpu_cpu_frames = 0;
        op22_gpu_total = op22_gpu_cpu = 0.0;
        op22_gpu_nacc = 0;
        op22_gpu_last_print = Device.dwTimeGlobal;
    }

    f.count = 0;
    HW.get_context(CHW::IMM_CTX_ID)->Begin(f.disjoint);
    op22_gpu_active = true;
    op22_gpu_mark("start");
}

void op22_gpu_count(int what, u32 n)
{
    if (op22_gpu_active && what >= 0 && what < 5)
        op22_gpu_cnt[what] += n;
}

void op22_gpu_mark(LPCSTR name)
{
    if (!op22_gpu_active)
        return;
    auto& f = op22_gpu_fr[op22_gpu_cur];
    if (f.count >= OP22_GPU_MARKS)
        return;
    HW.get_context(CHW::IMM_CTX_ID)->End(f.ts[f.count]);
    f.name[f.count] = name;
    f.count++;
    // OP22 (28.11): вызовы отрисовки и треугольники основного контекста (RCache.stat копится с начала кадра)
    if (!xr_strcmp(name, "gbuffer"))
    {
        op22_gpu_cnt[5] += RCache.stat.calls;
        op22_gpu_cnt[6] += RCache.stat.polys / 1000.0;
    }
    else if (!xr_strcmp(name, "post"))
    {
        op22_gpu_cnt[7] += RCache.stat.calls;
        op22_gpu_cnt[8] += RCache.stat.polys / 1000.0;
    }
}

void op22_gpu_frame_end()
{
    if (!op22_gpu_active)
        return;
    op22_gpu_mark("post");
    auto& f = op22_gpu_fr[op22_gpu_cur];
    HW.get_context(CHW::IMM_CTX_ID)->End(f.disjoint);
    f.used = true;
    op22_gpu_cur = (op22_gpu_cur + 1) % OP22_GPU_FRAMES;
    op22_gpu_active = false;
}

void CRender::render_forward()
{
    ZoneScoped;

    auto& dsgraph = get_imm_context();
    CBackend& cmd_list = dsgraph.cmd_list;

    //******* Main render - second order geometry (the one, that doesn't support deffering)
    //.todo: should be done inside "combine" with estimation of of luminance, tone-mapping, etc.
    {
        //	Igor: we don't want to render old lods on next frame.
        dsgraph.lstLODs.clear();

        auto& Env = g_pGamePersistent->Environment();
        Env.RenderLast(cmd_list); // rain/thunder-bolts

        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) && !fis_zero(Env.wetness_factor))
        {
            const Fvector& cam_pos = Device.vCameraPositionSaved;
            for (const auto& puddle : current_level_puddles)
            {
                if (cam_pos.distance_to_sqr(puddle.xform.c) > PUDDLES_RENDER_RANGE_SQR || !ViewBase.testSphere_dirty(puddle.xform.c, puddle.radius))
                    continue;

                cmd_list.set_Shader(Target->s_puddles);
                cmd_list.set_xform_world(puddle.xform);
                cmd_list.set_c("puddle_height", Env.wetness_factor * puddle.height);

                cmd_list.Render(6);
            }
        }

        dsgraph.r_dsgraph_render_graph(1); // normal level, secondary priority
        dsgraph.PortalTraverser.fade_render(cmd_list); // faded-portals
        dsgraph.r_dsgraph_render_sorted(); // strict-sorted geoms
    }
}
