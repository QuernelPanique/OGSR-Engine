#include "stdafx.h"
#include "../xrRender/dxRenderDeviceRender.h" // OP22 (03.12 scope3d all) DEV

// startup
void CRenderTarget::phase_scene_prepare()
{
    PIX_EVENT(phase_scene_prepare);

    // Thx to K.D.
    // We need to clean up G-buffer every frame to avoid "ghosting" on sky
    {
        const Fcolor color{}; // black

        RCache.ClearRT(rt_Position->pRT, color);
        RCache.ClearRT(rt_Color->pRT, color);
        RCache.ClearRT(rt_Accumulator->pRT, color);
        RCache.ClearRT(rt_heat->pRT, color);

        //очистка Z-буфера перенесена на этап до начала рендера неба
        //RCache.ClearZB(get_base_zb(), 1.0f, 0);
    }

    //	Igor: for volumetric lights
    m_bHasActiveVolumetric = false;
    m_bHasActiveVolumetric_spot = false; // OP22 (SSS 23)
    m_op22_ssfx_prep_done = false;
    m_op22_ao_early_done = false; // OP22 (06.12)
    //	Clear later if try to draw volumetric
}

// begin
void CRenderTarget::phase_scene_begin(CBackend& cmd_list)
{
    // Targets, use accumulator for temporary storage
    {
        u_setrt(cmd_list, rt_Position, rt_Color, rt_Velocity, rt_heat, rt_Base_Depth->pZRT[cmd_list.context_id]);
    }

    // Stencil - write 0x1 at pixel pos
    cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);

    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable();
}

// OP22 (02.12 scope3d) Stamp/clear one stencil bit, preserving world depth and the other stencil bits.
void CRenderTarget::op22_scope3d_stencil(CBackend& cmd_list, bool stamp)
{
    u_setrt(cmd_list, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);
    // Draw applies SRVs before targets; detach the mask RTV before binding it as an SRV.
    cmd_list.ApplyRTandZB();
    cmd_list.set_Element(s_op22_scope3d->E[0]);
    constexpr u32 bit = R_dsgraph_structure::op22_scope3d_stencil_bit;
    cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, stamp ? bit : 0, bit, bit,
        D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Geometry(TriangleGeom);
    cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1);
}

// OP22 (03.12 scope3d all) Cache both reticle bindings. Copy E[2]'s state and replace just its DDS slot.
void CRenderTarget::op22_scope3d_bind_reticle(const shared_str& texture)
{
    if (m_op22_scope3d_bound_texture == texture)
        return;

    m_op22_scope3d_bound_texture = texture;
    s_op22_scope3d_reticle_fit = nullptr;
    s_op22_scope3d_reticle_flat = nullptr;

    const auto texture_slot = [](const ref_selement& element, const char* name) {
        return element && !element->passes.empty() && element->passes[0]->constants
            ? element->passes[0]->constants->get(name) : ref_constant{};
    };
    if (!texture_slot(s_op22_scope3d->E[0], "s_scope3d_mask") || !texture_slot(s_op22_scope3d->E[1], "s_scope3d_mask"))
        return;

    const ref_texture reticle = DEV->_CreateTexture(texture.c_str());
    if (!reticle)
        return;

    reticle->Load();
    if (!reticle->get_SRView())
        return;

    ref_shader fitted;
    fitted.create("op22_scope3d_reticle_fit", texture.c_str());
    if (fitted && texture_slot(fitted->E[0], "s_scope3d_reticle"))
        s_op22_scope3d_reticle_fit = fitted->E[0];

    const auto& flat = s_op22_scope3d->E[2];
    const auto slot = texture_slot(flat, "s_scope3d_reticle");
    if (!slot || slot->type != RC_dx10texture || !flat->passes[0]->T)
        return;

    const auto& original = *flat->passes[0]->T;
    STextureList textures;
    textures.assign(original.begin(), original.end());
    const auto binding = std::find_if(textures.begin(), textures.end(),
        [&](const auto& item) { return item.first == slot->samp.index; });
    if (binding == textures.end())
        return;
    binding->second = reticle;

    SPass pass = *flat->passes[0];
    pass.dwFlags = 0;
    pass.T = DEV->_CreateTextureList(textures);
    ShaderElement element;
    element.flags = flat->flags;
    element.passes.push_back(DEV->_CreatePass(pass));
    s_op22_scope3d_reticle_flat = DEV->_CreateElement(std::move(element));
}

// OP22 (03.12 scope3d all) Offscreen is an accepted frame without a mask. A missing pass is a render refusal.
bool CRenderTarget::phase_op22_scope3d_hud(R_dsgraph_structure& dsgraph)
{
    if (Device.op22_scope3d_submit_frame != Device.dwFrame || !dsgraph.mapScopeHUD.empty() ||
        (!Device.op22_scope3d_offscreen && dsgraph.mapOp22Scope3DLens.empty()))
        return false;

    if (!rt_op22_scope3d_mask)
        rt_op22_scope3d_mask.create("$user$op22_scope3d_mask", GetRenderWidth(), GetRenderHeight(), DXGI_FORMAT_R8_UNORM);
    if (!s_op22_scope3d)
        s_op22_scope3d.create("op22_scope3d");
    if (s_op22_scope3d && s_op22_scope3d->E[0] && s_op22_scope3d->E[1])
        op22_scope3d_bind_reticle(Device.op22_scope3d_reticle_texture);

    if (!rt_op22_scope3d_mask || !rt_op22_scope3d_mask->pRT || !rt_tempzb || !rt_tempzb->pZRT[dsgraph.context_id] ||
        !s_op22_scope3d || !s_op22_scope3d->E[0] || !s_op22_scope3d->E[1] ||
        (!s_op22_scope3d_reticle_flat && !(ps_op22_scope3d_reticle_fit > 0.f && s_op22_scope3d_reticle_fit)))
        return false;

    if (Device.op22_scope3d_offscreen)
    {
        Device.op22_scope3d_hides_2d = true;
        return false;
    }

    auto& cmd_list = dsgraph.cmd_list;
    PIX_EVENT(scope3d_mask);
    auto* hud_depth = rt_tempzb->pZRT[cmd_list.context_id];
    cmd_list.ClearZB(hud_depth, 1.f);
    u_setrt(cmd_list, nullptr, nullptr, nullptr, hud_depth);
    dsgraph.r_dsgraph_render_op22_scope3d_depth();

    cmd_list.ClearRT(rt_op22_scope3d_mask, {});
    u_setrt(cmd_list, rt_op22_scope3d_mask, nullptr, nullptr, hud_depth);
    dsgraph.r_dsgraph_render_op22_scope3d_mask();

    op22_scope3d_stencil(cmd_list, true);
    phase_scene_begin(cmd_list);
    dsgraph.r_dsgraph_render_op22_scope3d_hud();
    op22_scope3d_stencil(cmd_list, false);
    phase_scene_begin(cmd_list);

    Device.op22_scope3d_frame = Device.dwFrame;
    Device.op22_scope3d_hides_2d = true;
    return true;
}
