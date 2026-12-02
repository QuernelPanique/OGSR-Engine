#include "stdafx.h"

#include "../../xr_3da/render.h"
#include "../../xr_3da/CustomHUD.h"

#include "FBasicVisual.h"
#include "HUDInitializer.h"

extern float psHUD_FOV;
extern float ps_r__LOD_k;

using namespace R_dsgraph;

void R_dsgraph_structure::r_dsgraph_render_graph_static(const u32 _priority, const bool skip_tree_branches)
{
    Device.Statistic->RenderDUMP.Begin();

    cmd_list.set_xform_world(Fidentity);

    // **************************************************** NORMAL
    {
        ZoneScopedN("dsgraph_render_static");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_static);

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapNormalPasses[_priority][iPass];

            if (map.empty())
                continue;

            ID3DState* state{};
            STextureList* textures{};

            normalSorted.reserve(map.size());
            // OP22 (28.11 perf): сортируем только проходы с геометрией.
            for (auto it = map.begin(); it != map.end(); ++it)
            {
                if (!it->second.items->empty() || !it->second.trees->empty())
                    normalSorted.push_back(it);
            }

            std::ranges::sort(normalSorted, [](const auto& a, const auto& b) { return a->second.ssa > b->second.ssa; });

            for (auto& it : normalSorted)
            {
                cmd_list.set_VS(it->first->vs);
                cmd_list.set_GS(it->first->gs);
                cmd_list.set_PS(it->first->ps);
                cmd_list.set_HS(it->first->hs);
                cmd_list.set_DS(it->first->ds);

                cmd_list.set_Constants(it->first->constants);
                if (it->first->state._get()->state != state)
                {
                    cmd_list.set_States(state = it->first->state._get()->state);
                }
                if (it->first->T._get() != textures)
                {
                    cmd_list.set_Textures(textures = it->first->T._get());
                    cmd_list.apply_lmaterial();
                }

                const mapNormalItems& items = it->second;

                auto& normal_items = *items.items;
                // sort by SSA
                std::ranges::sort(normal_items, [](const auto& lhs, const auto& rhs) {
                    return lhs.ssa > rhs.ssa;
                });
                for (const auto& item : normal_items)
                {
                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);

                    {
                        ZoneScopedNHot("render_static_visual");

                        item.pVisual->Render(cmd_list, clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f), phase != CRender::PHASE_NORMAL);
                    }
                }

                if (!items.trees->empty())
                {
                    cmd_list.set_c("benders_setup",
                                   Fvector4{ps_ssfx_int_grass_params_1.x, ps_ssfx_int_grass_params_1.y, ps_ssfx_int_grass_params_1.z,
                                            ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES) ? ps_ssfx_grass_interactive.y : 0.f});

                    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES))
                    {
                        static const shared_str benders_pos{"benders_pos"}, benders_pos_old{"benders_pos_old"};

                        Fvector4* c_grass{};
                        cmd_list.get_ConstantDirect(benders_pos, sizeof grass_shader_data.pos + sizeof grass_shader_data.dir, reinterpret_cast<void**>(&c_grass), nullptr, nullptr);
                        if (c_grass)
                        {
                            std::memcpy(c_grass, &grass_shader_data.pos, sizeof grass_shader_data.pos);
                            std::memcpy(c_grass + std::size(grass_shader_data.pos), &grass_shader_data.dir, sizeof grass_shader_data.dir);
                        }

                        Fvector4* b_pos_old{};
                        cmd_list.get_ConstantDirect(benders_pos_old, sizeof grass_shader_data_old.pos + sizeof grass_shader_data_old.dir, reinterpret_cast<void**>(&b_pos_old),
                                                    nullptr, nullptr);
                        if (b_pos_old)
                        {
                            std::memcpy(b_pos_old, &grass_shader_data_old.pos, sizeof grass_shader_data_old.pos);
                            std::memcpy(b_pos_old + std::size(grass_shader_data_old.pos), &grass_shader_data_old.dir, sizeof grass_shader_data_old.dir);
                        }
                    }

                    const float lod = 1.f; // fixed lod for shaders
                    cmd_list.lod.set_lod(lod);

                    for (const auto& tree : *items.trees)
                    {
                        {
                            ZoneScopedNHot("render_static_visual_trees");

                            if (skip_tree_branches && tree.second.pVisual->GetShaderFlags(SE_R2_SHADOW).bTreeBranch)
                                continue;

                            tree.second.pVisual->RenderInstanced(cmd_list, tree.second.data);
                        }
                    }
                }
            }
            normalSorted.clear();
            map.clear(); // OP22 (28.11 perf): возвращаем узлы и очищаем данные прохода.
        }
    }
}

void R_dsgraph_structure::r_dsgraph_render_graph_dynamic(u32 _priority)
{
    // **************************************************** MATRIX
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    {
        ZoneScopedN("dsgraph_render_dynamic");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_dynamic);

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapMatrixPasses[_priority][iPass];

            ID3DState* state{};
            STextureList* textures{};

            for (const auto& it : map)
            {
                if (it.second.items->empty())
                    continue;

                // cmd_list.set_Pass(it->first);

                cmd_list.set_VS(it.first->vs);
                cmd_list.set_GS(it.first->gs);
                cmd_list.set_PS(it.first->ps);
                cmd_list.set_HS(it.first->hs);
                cmd_list.set_DS(it.first->ds);

                cmd_list.set_Constants(it.first->constants);
                if (it.first->state._get()->state != state)
                {
                    cmd_list.set_States(state = it.first->state._get()->state);
                }
                if (it.first->T._get() != textures)
                {
                    cmd_list.set_Textures(textures = it.first->T._get());
                    cmd_list.apply_lmaterial();
                }

                const mapMatrixItems& items = it.second;
                for (auto& item : *items.items)
                {
                    cmd_list.set_xform_world(item.Matrix);
                    RImplementation.apply_object(cmd_list, item.pObject, phase == CRender::PHASE_NORMAL);
                    cmd_list.apply_lmaterial();

                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);
                    item.pVisual->Render(cmd_list, lod, phase != CRender::PHASE_NORMAL);
                }
            }
            map.clear(); // OP22 (28.11 perf): возвращаем узлы в пул динамики.
        }
    }

    Device.Statistic->RenderDUMP.End();
}

void R_dsgraph_structure::r_dsgraph_render_graph(const u32 _priority, const bool skip_tree_branches)
{    
    PIX_EVENT_CTX(cmd_list, dsgraph_render_graph);

    r_dsgraph_render_graph_static(_priority, skip_tree_branches);
    r_dsgraph_render_graph_dynamic(_priority);
}

namespace
{
// OP22 (02.12 scope3d) Override HUD pass states after the original materials are bound.
enum class HudPass { Normal, Scope3DDepth, Scope3DColor };

template <class T, HudPass pass = HudPass::Normal> // OP22 (02.12 scope3d)
void render_item(u32 context_id, const T& item)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    dxRender_Visual* V = item.second.pVisual;
    VERIFY(V && V->shader._get());

    dsgraph.cmd_list.set_Element(item.second.se);

    // OP22 (02.12 scope3d) Preserve material alpha tests in the scratch depth pass.
    if constexpr (pass == HudPass::Scope3DDepth)
    {
        dsgraph.cmd_list.set_Stencil(FALSE);
        dsgraph.cmd_list.set_ColorWriteEnable(0);
    }
    else if constexpr (pass == HudPass::Scope3DColor)
    {
        dsgraph.cmd_list.set_Stencil(TRUE, D3DCMP_EQUAL, 0x01, R_dsgraph_structure::op22_scope3d_stencil_bit, 0x7f,
            D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
    }

    dsgraph.cmd_list.set_xform_world(item.second.Matrix);
    RImplementation.apply_object(dsgraph.cmd_list, item.second.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
    dsgraph.cmd_list.apply_lmaterial();

    // Change culling mode if HUD meshes were flipped
    // if (cullMode != CULL_NONE)
    //{
    //     cmd_list.set_CullMode(cullMode == CULL_CW ? CULL_CCW : CULL_CW);
    // }

    const float lod = calcLOD(item.first);
    dsgraph.cmd_list.lod.set_lod(lod); // !!!
    V->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
}

template <class T>
ICF void sort_front_to_back_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_left_right(context_id, render_item);
    vec.clear();
}

template <class T>
ICF void sort_back_to_front_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_right_left(context_id, render_item);
    vec.clear();
}

void render_large_map(const u32 context_id, mapSortedLarge_T& map)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    ID3DState* state{};
    STextureList* textures{};

    for (const auto& it : map)
    {
        if (it.second.items->empty())
            continue;

        // cmd_list.set_Pass(it->first);

        dsgraph.cmd_list.set_VS(it.first->vs);
        dsgraph.cmd_list.set_GS(it.first->gs);
        dsgraph.cmd_list.set_PS(it.first->ps);
        dsgraph.cmd_list.set_HS(it.first->hs);
        dsgraph.cmd_list.set_DS(it.first->ds);

        dsgraph.cmd_list.set_Constants(it.first->constants);
        if (it.first->state._get()->state != state)
        {
            dsgraph.cmd_list.set_States(state = it.first->state._get()->state);
        }
        if (it.first->T._get() != textures)
        {
            dsgraph.cmd_list.set_Textures(textures = it.first->T._get());
            dsgraph.cmd_list.apply_lmaterial();
        }

        const mapMatrixItems& items = it.second;
        for (auto& item : *items.items)
        {
            dsgraph.cmd_list.set_xform_world(item.Matrix);
            RImplementation.apply_object(dsgraph.cmd_list, item.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
            dsgraph.cmd_list.apply_lmaterial();

            const float lod = calcLOD(item.ssa);
            dsgraph.cmd_list.lod.set_lod(lod);
            item.pVisual->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
        }
    }
    map.clear(); // OP22 (28.11 perf): возвращаем узлы в пул искажений.
}
} // namespace

//////////////////////////////////////////////////////////////////////////
// HUD render
void R_dsgraph_structure::r_dsgraph_render_hud()
{
    if (!mapHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapHUD);

        RImplementation.rmNormal(cmd_list);
    }
}

// OP22 (02.12 scope3d) Opaque coverage before the disk, with the usual HUD depth range.
void R_dsgraph_structure::r_dsgraph_render_op22_scope3d_depth()
{
    CHUDTransformHelper initializer(cmd_list, true, true);
    RImplementation.rmNear(cmd_list);
    mapHUD.traverse_left_right(context_id, render_item<mapSorted_T::value_type, HudPass::Scope3DDepth>);
    RImplementation.rmNormal(cmd_list);
}

// OP22 (02.12 scope3d) Rasterize visible aperture coverage against scratch HUD depth.
void R_dsgraph_structure::r_dsgraph_render_op22_scope3d_mask()
{
    CHUDTransformHelper initializer(cmd_list, true, true);
    RImplementation.rmNear(cmd_list);
    sort_front_to_back_render_and_clean(context_id, mapOp22Scope3DLens);
    RImplementation.rmNormal(cmd_list);
}

// OP22 (02.12 scope3d) Write the usual HUD G-buffer where no visible aperture was stamped.
void R_dsgraph_structure::r_dsgraph_render_op22_scope3d_hud()
{
    CHUDTransformHelper initializer(cmd_list, true, true);
    RImplementation.rmNear(cmd_list);
    mapHUD.traverse_left_right(context_id, render_item<mapSorted_T::value_type, HudPass::Scope3DColor>);
    mapHUD.clear();
    RImplementation.rmNormal(cmd_list);
}

void R_dsgraph_structure::r_dsgraph_render_hud_scope_depth()
{
    if (!mapScopeHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_scope_depth);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNormal(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapScopeHUD);
    }
}

void R_dsgraph_structure::r_dsgraph_render_hud_ui()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_ui);

    CHUDTransformHelper initializer(cmd_list,true, true);

    RImplementation.rmNear(cmd_list);
    g_hud->RenderActiveItemUI();
    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_sorted()
{
    ZoneScoped;

    if (!mapSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_sorted);

        sort_back_to_front_render_and_clean(context_id, mapSorted);
    }

    if (!mapHUDSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_sorted);

        CHUDTransformHelper initializer(cmd_list,true, true);

        RImplementation.rmNear(cmd_list);

        sort_back_to_front_render_and_clean(context_id, mapHUDSorted);

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_scope_sorted(const bool upscaled)
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_scope_sorted);

    CHUDTransformHelper initializer(cmd_list, true, true);

    RImplementation.rmNear(cmd_list);

    sort_back_to_front_render_and_clean(context_id, upscaled ? mapScopeHUDSorted2 : mapScopeHUDSorted);

    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
// OP22 (SSS 23): вода (перенос water_node / water_node_ssr xray-monolith). Список не очищается - его рисуют два раза
// (отражения и сама вода), очистка - CRenderTarget::phase_ssfx_water (mapWater.clear()).
void R_dsgraph_structure::r_dsgraph_render_water(ShaderElement* se, const std::function<void(CBackend&)>& setup)
{
    ZoneScoped;

    if (mapWater.empty())
        return;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_water);

    waterItems.clear();
    mapWater.get_left_right(waterItems);

    for (const auto& item : waterItems)
    {
        dxRender_Visual* V = item.pVisual;
        VERIFY(V && V->shader._get());

        cmd_list.set_Element(se ? se : item.se);
        cmd_list.set_xform_world(item.Matrix);
        RImplementation.apply_object(cmd_list, item.pObject, true);
        cmd_list.apply_lmaterial();
        setup(cmd_list);

        const float lod = calcLOD(item.ssa);
        cmd_list.lod.set_lod(lod);
        V->Render(cmd_list, lod, false);
    }
}

void R_dsgraph_structure::r_dsgraph_render_emissive(bool clear)
{
    ZoneScoped;

    if (!mapEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_emissive);

        // sort_front_to_back_render_and_clean(context_id, mapEmissive);
        mapEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapEmissive.clear();
    }

    if (!mapHUDEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_emissive);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        //sort_front_to_back_render_and_clean(context_id, mapHUDEmissive);
        mapHUDEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapHUDEmissive.clear();

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_wmarks()
{
    if (!mapWmark.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_wmarks);

        // Sorted (back to front)
        sort_front_to_back_render_and_clean(context_id, mapWmark);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_distort()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_distort);

    // Sorted (back to front)
    render_large_map(context_id, mapDistort);
}
