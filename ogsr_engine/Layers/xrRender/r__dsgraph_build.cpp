#include "stdafx.h"

#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/irenderable.h"
#include "../../xr_3da/CustomHUD.h"

#include "fhierrarhyvisual.h"
#include "SkeletonCustom.h"
#include "flod.h"
#include "particlegroup.h"
#include "FTreeVisual.h"
#include "../xr_3da/x_ray.h"

#include <span>

using namespace R_dsgraph;

//u32 mapNormalItems::instance_cnt = 0;
//u32 mapMatrixItems::instance_cnt = 0;

// Static geometry optimization
#define O_S_L1_S_LOW 10.f // geometry 3d volume size
#define O_S_L1_D_LOW 150.f // distance, after which it is not rendered
#define O_S_L2_S_LOW 100.f
#define O_S_L2_D_LOW 200.f
#define O_S_L3_S_LOW 500.f
#define O_S_L3_D_LOW 250.f
#define O_S_L4_S_LOW 2500.f
#define O_S_L4_D_LOW 350.f
#define O_S_L5_S_LOW 7000.f
#define O_S_L5_D_LOW 400.f

#define O_S_L1_S_MED 25.f
#define O_S_L1_D_MED 50.f
#define O_S_L2_S_MED 200.f
#define O_S_L2_D_MED 150.f
#define O_S_L3_S_MED 1000.f
#define O_S_L3_D_MED 200.f
#define O_S_L4_S_MED 2500.f
#define O_S_L4_D_MED 300.f
#define O_S_L5_S_MED 7000.f
#define O_S_L5_D_MED 400.f

#define O_S_L1_S_HII 50.f
#define O_S_L1_D_HII 50.f
#define O_S_L2_S_HII 400.f
#define O_S_L2_D_HII 150.f
#define O_S_L3_S_HII 1500.f
#define O_S_L3_D_HII 200.f
#define O_S_L4_S_HII 5000.f
#define O_S_L4_D_HII 300.f
#define O_S_L5_S_HII 20000.f
#define O_S_L5_D_HII 350.f

#define O_S_L1_S_ULT 50.f
#define O_S_L1_D_ULT 35.f
#define O_S_L2_S_ULT 500.f
#define O_S_L2_D_ULT 125.f
#define O_S_L3_S_ULT 1750.f
#define O_S_L3_D_ULT 175.f
#define O_S_L4_S_ULT 5250.f
#define O_S_L4_D_ULT 250.f
#define O_S_L5_S_ULT 25000.f
#define O_S_L5_D_ULT 300.f


constexpr Fvector4 o_optimize_static_l1_dist{O_S_L1_D_LOW, O_S_L1_D_MED, O_S_L1_D_HII, O_S_L1_D_ULT};
constexpr Fvector4 o_optimize_static_l1_size{O_S_L1_S_LOW, O_S_L1_S_MED, O_S_L1_S_HII, O_S_L1_S_ULT};
constexpr Fvector4 o_optimize_static_l2_dist{O_S_L2_D_LOW, O_S_L2_D_MED, O_S_L2_D_HII, O_S_L2_D_ULT};
constexpr Fvector4 o_optimize_static_l2_size{O_S_L2_S_LOW, O_S_L2_S_MED, O_S_L2_S_HII, O_S_L2_S_ULT};
constexpr Fvector4 o_optimize_static_l3_dist{O_S_L3_D_LOW, O_S_L3_D_MED, O_S_L3_D_HII, O_S_L3_D_ULT};
constexpr Fvector4 o_optimize_static_l3_size{O_S_L3_S_LOW, O_S_L3_S_MED, O_S_L3_S_HII, O_S_L3_S_ULT};
constexpr Fvector4 o_optimize_static_l4_dist{O_S_L4_D_LOW, O_S_L4_D_MED, O_S_L4_D_HII, O_S_L4_D_ULT};
constexpr Fvector4 o_optimize_static_l4_size{O_S_L4_S_LOW, O_S_L4_S_MED, O_S_L4_S_HII, O_S_L4_S_ULT};
constexpr Fvector4 o_optimize_static_l5_dist{O_S_L5_D_LOW, O_S_L5_D_MED, O_S_L5_D_HII, O_S_L5_D_ULT};
constexpr Fvector4 o_optimize_static_l5_size{O_S_L5_S_LOW, O_S_L5_S_MED, O_S_L5_S_HII, O_S_L5_S_ULT};

#define BASE_FOV 67.f

extern float ps_r__LOD_k;

float r_ssaDISCARD;
float r_ssaLOD_A, r_ssaLOD_B;
float r_ssaGLOD_start, r_ssaGLOD_end;
float r_ssaHZBvsTEX;

// Aproximate, adjusted by fov, distance from camera to position (For right work when looking though binoculars and scopes)
namespace
{
IC float GetDistFromCamera(const Fvector& from_position)
{
    const float distance = Device.vCameraPosition.distance_to(from_position);
    const float fov_K = BASE_FOV / Device.fFOV;
    const float adjusted_distane = distance / fov_K;

    return adjusted_distane;
}

IC bool IsValuableToRender(dxRender_Visual* pVisual, const bool sm, const bool ignore_optimize = false)
{
    if (ignore_optimize)
        return true;

    if (opt_static_geom >= 1)
    {
        const float sphere_volume = pVisual->getVisData().sphere.volume();

        const float adjusted_distance = GetDistFromCamera(pVisual->getVisData().sphere.P);

        if (sm && opt_shadow_geom) // Highest cut off for shadow map
        {
            if (sphere_volume < 50000.f && adjusted_distance > ps_ssfx_shadow_cascades.z)
                // don't need geometry behind the farest sun shadow cascade
                return false;

            if ((sphere_volume < o_optimize_static_l1_size.z) && (adjusted_distance > o_optimize_static_l1_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l2_size.z) && (adjusted_distance > o_optimize_static_l2_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l3_size.z) && (adjusted_distance > o_optimize_static_l3_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l4_size.z) && (adjusted_distance > o_optimize_static_l4_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l5_size.z) && (adjusted_distance > o_optimize_static_l5_dist.z))
                return false;

            return true;
        }

        {
            if (pVisual->Type == MT_LOD || pVisual->Type == MT_TREE_PM || pVisual->Type == MT_TREE_ST)
                return true;

            if (opt_static_geom == 2)
            {
                if ((sphere_volume < o_optimize_static_l1_size.y) && (adjusted_distance > o_optimize_static_l1_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.y) && (adjusted_distance > o_optimize_static_l2_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.y) && (adjusted_distance > o_optimize_static_l3_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.y) && (adjusted_distance > o_optimize_static_l4_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.y) && (adjusted_distance > o_optimize_static_l5_dist.y))
                    return false;
            }
            else if (opt_static_geom == 3)
            {
                if ((sphere_volume < o_optimize_static_l1_size.z) && (adjusted_distance > o_optimize_static_l1_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.z) && (adjusted_distance > o_optimize_static_l2_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.z) && (adjusted_distance > o_optimize_static_l3_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.z) && (adjusted_distance > o_optimize_static_l4_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.z) && (adjusted_distance > o_optimize_static_l5_dist.z))
                    return false;
            }
            else if (opt_static_geom == 4)
            {
                if ((sphere_volume < o_optimize_static_l1_size.w) && (adjusted_distance > o_optimize_static_l1_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.w) && (adjusted_distance > o_optimize_static_l2_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.w) && (adjusted_distance > o_optimize_static_l3_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.w) && (adjusted_distance > o_optimize_static_l4_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.w) && (adjusted_distance > o_optimize_static_l5_dist.w))
                    return false;
            }
            else
            {
                if ((sphere_volume < o_optimize_static_l1_size.x) && (adjusted_distance > o_optimize_static_l1_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.x) && (adjusted_distance > o_optimize_static_l2_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.x) && (adjusted_distance > o_optimize_static_l3_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.x) && (adjusted_distance > o_optimize_static_l4_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.x) && (adjusted_distance > o_optimize_static_l5_dist.x))
                    return false;
            }
        }
    }

    return true;
}

ICF float CalcSSA(float& dist_sqr, const Fvector& C, const float R)
{
    dist_sqr = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / dist_sqr;
}
ICF float CalcHudSSA(float& dist_sqr, const Fvector& C, dxRender_Visual* V)
{
    const float R = V->getVisData().sphere.R /* + 0*/;
    dist_sqr = Fvector{}.distance_to_sqr(C) + EPS;
    return R / dist_sqr;
}
} // namespace

void R_dsgraph_structure::r_dsgraph_insert_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform, Fvector& center)
{
    if (pVisual->getVisData().marker[context_id] == marker)
        return;
    pVisual->getVisData().marker[context_id] = marker;

    //ZoneScoped;

    float dist_sqr;
    float SSA;
    if (root && root->renderable_HUD())
        SSA = CalcHudSSA(dist_sqr, center, pVisual);
    else
        SSA = CalcSSA(dist_sqr, center, pVisual->getVisData().sphere.R /*+ 0*/);

    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    ShaderElement* sh_d = &*pVisual->shader->E[4];
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && pmask[sh_d->flags.iPriority / 2])
    {
        mapMatrixItems& matrixItems = mapDistort[sh_d->passes[0]._get()];
        matrixItems.items->emplace_back(_MatrixItem{.ssa = SSA, .pObject = root, .pVisual = pVisual, .Matrix = xform});
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_dynamic(pVisual, dist_sqr, root ? root->renderable_HUD() : false, phase);
    if (nullptr == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;

    // HUD rendering
    if (root && root->renderable_HUD())
    {
        // OP22 (03.12 scope3d all) Only the current HUD submission can route E[5] to the aperture mask.
        if (pVisual == Device.op22_scope3d_visual && Device.op22_scope3d_submit_frame == Device.dwFrame && phase == CRender::PHASE_NORMAL)
        {
            if (auto* mask = pVisual->shader->E[5]._get())
            {
                mapOp22Scope3DLens.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, mask}));
                return;
            }
        }
        extern bool Is3dssZoomed;
        if (sh->flags.iScopeLense)
        {
            if (Is3dssZoomed)
            {
                mapHUD.insert_anyway(EPS, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                mapScopeHUD.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                // Simp: этот костыль пусть работает только в OGSR GA, там прицелы с ним приемлемо выглядят.
                if (IS_OGSR_GA && ps_r_pp_aa_mode == DLSS || ps_r_pp_aa_mode == FSR3 || ps_r_pp_aa_mode == TAA || ps_r2_ls_flags.test(R2FLAG_DBG_TAA_JITTER_ENABLE))
                {
                    mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                    mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                    mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                    mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                }
                mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[2]}));
                mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[4]}));
            }
            else
            {
                mapHUD.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= &*pVisual->shader->E[3]}));
            }
            return;
        }

        if (sh->flags.bStrictB2F && !Is3dssZoomed)
        {
            mapHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));
            return;
        }

        mapHUD.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));

        if (sh->flags.bEmissive && sh_d && !Is3dssZoomed)
        {
            mapHUDEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh_d}));
        }
        return;
    }

    // Shadows registering

    if (root && root->renderable_Invisible())
        return;

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, sh}));
        return;
    }

    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive && sh_d)
    {
        mapEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh_d}));
    }
    if (sh->flags.bWmark && pmask_wmark)
    {
        mapWmark.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));
        return;
    }

    ASSERT_FMT(sh->passes.size() <= SHADER_PASSES_MAX, "max pass should be <= 2! shader [%s]", pVisual->shader->dbg_shader_name.c_str());

    mapMatrixCount++;

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        mapMatrix_T& map = mapMatrixPasses[sh->flags.iPriority / 2][iPass];
        SPass* pass = sh->passes[iPass]._get();
        mapMatrixItems& matrixItems = map[pass];

        matrixItems.items->emplace_back(_MatrixItem{.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform});
    }
}

void R_dsgraph_structure::r_dsgraph_insert_static(dxRender_Visual* pVisual)
{
    if (pVisual->getVisData().marker[context_id] == marker)
        return;
    pVisual->getVisData().marker[context_id] = marker;

    //ZoneScoped;

    if (smap_min_radius > 0.f && pVisual->getVisData().sphere.R < smap_min_radius) // OP22
        return;

    float dist_sqr;
    const float SSA = CalcSSA(dist_sqr, pVisual->getVisData().sphere.P, pVisual->getVisData().sphere.R /*+ 0*/);
    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && pmask[sh_d->flags.iPriority / 2])
    {
        mapMatrixItems& matrixItems = mapDistort[sh_d->passes[0]._get()];
        matrixItems.items->emplace_back(_MatrixItem{.ssa = SSA, .pObject = nullptr, .pVisual = pVisual, .Matrix = Fidentity});
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual, dist_sqr, phase);
    if (nullptr == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;

    // OP22 (SSS 23, как xray-monolith): обычная вода - своя очередь, рисуется в CRenderTarget::phase_combine
    if (sh->flags.isWater && RImplementation.o.ssfx_water && phase == CRender::PHASE_NORMAL)
    {
        mapWater.insert_anyway(dist_sqr, _MatrixItemS({SSA, nullptr, pVisual, Fidentity, sh}));
        return;
    }

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, nullptr, pVisual, Fidentity, sh}));
        return;
    }

    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive)
    {
        mapEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= nullptr, .pVisual= pVisual, .Matrix= Fidentity, .se= sh_d})); // sh_d -> L_special
    }
    if (sh->flags.bWmark && pmask_wmark)
    {
        mapWmark.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= nullptr, .pVisual= pVisual, .Matrix= Fidentity, .se= sh}));
        return;
    }

    if (val_feedback && counter_S == val_feedback_breakp)
        val_feedback->feedback_callback(pVisual);

    counter_S++;

    {
        //ZoneScopedN("mapNormalPasses");

        ASSERT_FMT(sh->passes.size() <= SHADER_PASSES_MAX, "max pass should be <= 2! shader [%s]", pVisual->shader->dbg_shader_name.c_str());
        ASSERT_FMT(sh->flags.iPriority / 2 <= 1, "sh->flags.iPriority / 2 <= 1! shader [%s]", pVisual->shader->dbg_shader_name.c_str());

        mapNormalCount++;

        for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
        {
            mapNormal_T& map = mapNormalPasses[sh->flags.iPriority / 2][iPass];
            SPass* pass = sh->passes[iPass]._get();
            mapNormalItems& normalItems = map[pass];

            normalItems.ssa = std::max(SSA, normalItems.ssa);

            if (pVisual->base_crc)
            {
                const float lod = calcLOD(SSA);
                pVisual->select_lod_id(clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f), context_id, phase != CRender::PHASE_NORMAL);

                if (auto it = normalItems.trees->find(pVisual->crc[context_id]); it != normalItems.trees->end())
                {
                    it->second.data.push_back(&pVisual->tree_data);
                }
                else
                {
                    (*normalItems.trees)[pVisual->crc[context_id]] = _TreeItem{.pVisual = pVisual, .data = {&pVisual->tree_data}};
                }
            }
            else
            {
                normalItems.items->emplace_back(_NormalItem{.ssa= SSA, .pVisual= pVisual});
            }
        }
    }
}

void R_dsgraph_structure::add_leafs_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform)
{
    if (!pVisual)
        return;

    ZoneScoped;

    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP: {
        if (phase == CRender::PHASE_NORMAL)
        {
            // Add all children, doesn't perform any tests
            const PS::CParticleGroup* pG = smart_cast<PS::CParticleGroup*>(pVisual);
            for (auto& I : pG->items)
            {
                if (I._effect)
                    add_leafs_dynamic(root, I._effect, xform);
                for (const auto& pit : I._children_related)
                    add_leafs_dynamic(root, pit, xform);
                for (const auto& pit : I._children_free)
                    add_leafs_dynamic(root, pit, xform);
            }
        }
    }
        return;
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
            if (Vis->getRZFlag())
                add_leafs_dynamic(root, Vis, xform);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        const auto pV = smart_cast<CKinematics*>(pVisual);
        BOOL _use_lod = FALSE;
        if (pV->m_lod)
        {
            Fvector Tpos;
            float dist_sqr;
            xform.transform_tiny(Tpos, pV->getVisData().sphere.P);
            const float ssa = CalcSSA(dist_sqr, Tpos, pV->getVisData().sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod)
        {
            add_leafs_dynamic(root, pV->m_lod, xform);
        }
        else
        {
            if (phase == CRender::PHASE_NORMAL)
            {
                pV->CalculateBones(TRUE);
                pV->CalculateWallmarks(root ? root->renderable_HUD() : false); //. bug?
            }

            for (dxRender_Visual* Vis : pV->children)
                if (Vis->getRZFlag())
                    add_leafs_dynamic(root, Vis, xform);
        }
    }
        return;
    default: {
        // General type of visual
        // Calculate distance to it's center
        Fvector Tpos;
        xform.transform_tiny(Tpos, pVisual->getVisData().sphere.P);
        r_dsgraph_insert_dynamic(root, pVisual, xform, Tpos);
    }
        return;
    }
}

// OP22 (29.11 gamma): одни и те же проверки для обычного спуска и сохранённого списка.
IC bool R_dsgraph_structure::static_node_visible(dxRender_Visual* visual, vis_data& vis)
{
    if (vis.marker[context_id] == marker)
        return false;
    if (phase == CRender::PHASE_NORMAL && !RImplementation.HOM.visible(vis))
        return false;
    return visual->ignore_optimization || IsValuableToRender(visual, phase != CRender::PHASE_NORMAL);
}

void R_dsgraph_structure::add_leafs_static(dxRender_Visual* pVisual)
{
    ZoneScopedHot;

    if (!static_node_visible(pVisual, pVisual->getVisData()))
        return;

    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP: {
        // Xottab_DUTY: for dynamic objects we need matrix,
        // which is nullptr, when we use add_leafs_static
        Log("Dynamic particles added via static procedure.");
        NODEFAULT;
    }
        return;
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
            if (Vis->getRZFlag())
                add_leafs_static(Vis);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        R_ASSERT(false, "SKELETON in static !");
    }
        return;
    case MT_LOD: {
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_LOD))
        {
            return;
        }

        const auto pV = smart_cast<FLOD*>(pVisual);
        float D;
        float ssa = CalcSSA(D, pV->getVisData().sphere.P, pV->getVisData().sphere.R /*+ 0*/) * pV->lod_factor;

        if (ssa < r_ssaLOD_A && phase == CRender::PHASE_NORMAL)
        {
            lstLODs.emplace_back(ssa, pVisual);
        }

        //if (ssa < r_ssaDISCARD)
        //    return;

        if (ssa > r_ssaLOD_B || phase != CRender::PHASE_NORMAL)
        {
            // Add all children, doesn't perform any tests
            for (dxRender_Visual* Vis : pV->children)
                add_leafs_static(Vis);
        }
    }
        return;
    default: {
        if (max_render_distance > 0.f) // check used only for light render
        {

            if (render_position.distance_to(pVisual->getVisData().sphere.P) - pVisual->getVisData().sphere.R / 2 > max_render_distance)
                return;
        }

        bool is_normal = pVisual->Type == MT_NORMAL;
        bool is_tree = pVisual->Type == MT_TREE_ST;
        bool is_tree_progressive = pVisual->Type == MT_TREE_PM;
        bool is_progressive = pVisual->Type == MT_PROGRESSIVE;

        if (is_normal && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_NORMAL))
        {
            return;
        }
        if (is_tree && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_TREE))
        {
            return;
        }
        if (is_tree_progressive && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_TREE_PROGRESSIVE))
        {
            return;
        }
        if (is_progressive && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_PROGRESSIVE))
        {
            return;
        }

        // General type of visual
        r_dsgraph_insert_static(pVisual);
    }
    }
}

void R_dsgraph_structure::add_static(dxRender_Visual* pVisual, const CFrustum& view, u32 planes)
{
    ZoneScopedHot; // OP22: горячая зона

    vis_data& vis = pVisual->getVisData();
    if (!static_node_visible(pVisual, vis))
        return;

    // Check frustum visibility and calculate distance to visual's center
    const EFC_Visible VIS = view.testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;

    // If we get here visual is visible or partially visible

    switch (pVisual->Type)
    {
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
        {
            if (Vis->getRZFlag())
            {
                if (fcvPartial == VIS)
                {
                    add_static(Vis, view, planes);
                }
                else
                {
                    add_leafs_static(Vis);
                }
            }
        }
    }
    break;
    default: {
        add_leafs_static(pVisual);
    }
    break;
    }
}

namespace
{
// OP22 (29.11 gamma): маски плоскостей передаются одним спуском, по образцу xray-monolith (themrdemonized).
// Списки по фрустумам сохраняют очередность HOM, вставки и повторных добавлений LOD в OGSR.
struct StaticFrustumPlan
{
    const CFrustum* frustum;
    StaticTraversalPlan* entries;
    u32 planes;
    size_t hierarchy_entry;
};

struct StaticPlanBuilder
{
    // Буферы по глубине переиспользуются у соседних узлов. Добавление глубины не смещает буферы родителей.
    xr_deque<xr_vector<StaticFrustumPlan>> child_frustums;
    bool keep_hom_visits;

    void collect(dxRender_Visual* visual, std::span<const StaticFrustumPlan> frustums, size_t depth = 0, bool check_rz = false)
    {
        using Action = StaticTraversalEntry::Action;
        auto& vis = visual->getVisData();
        const bool hierarchy = visual->Type == MT_HIERRARHY;
        // Обычный путь вызывает HOM даже у узла, который затем отвергается плоскостью фрустума.
        const bool test_hom_on_reject = keep_hom_visits && vis.hom_tested != Device.dwFrame && vis.hom_frame <= Device.dwFrame;
        xr_vector<StaticFrustumPlan>* partial = nullptr;

        for (const auto& input : frustums)
        {
            auto& plan = *input.entries;
            u32 planes = input.planes;
            const auto visibility = input.frustum->testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
            if (visibility == fcvNone)
            {
                if (test_hom_on_reject)
                    plan.push_back({visual, 0, Action::TestHOM, check_rz});
            }
            else if (!hierarchy || visibility == fcvFully)
            {
                plan.push_back({visual, 0, Action::AddLeafs, check_rz});
            }
            else
            {
                if (!partial)
                {
                    if (child_frustums.size() == depth)
                        child_frustums.emplace_back();
                    partial = &child_frustums[depth];
                    partial->clear();
                }
                partial->push_back({input.frustum, &plan, planes, plan.size()});
                plan.push_back({visual, 0, Action::VisitHierarchy, check_rz});
            }
        }

        if (partial)
        {
            for (auto* child : smart_cast<FHierrarhyVisual*>(visual)->children)
                collect(child, *partial, depth + 1, true);

            for (const auto& input : *partial)
                (*input.entries)[input.hierarchy_entry].subtree_end = input.entries->size();
        }
    }
};
} // namespace

// OP22 (29.11 gamma): выполняем проверки текущего кадра в исходном порядке обхода каждого фрустума.
void R_dsgraph_structure::apply_static_plan(const StaticTraversalPlan& plan)
{
    for (size_t index = 0; index < plan.size();)
    {
        const auto& entry = plan[index++];
        auto* visual = entry.visual;
        const bool rz_enabled = !entry.check_rz || visual->getRZFlag();
        switch (entry.action)
        {
        case StaticTraversalEntry::Action::AddLeafs:
            if (rz_enabled)
                add_leafs_static(visual);
            break;
        case StaticTraversalEntry::Action::VisitHierarchy:
            if (!rz_enabled || !static_node_visible(visual, visual->getVisData()))
                index = entry.subtree_end;
            break;
        case StaticTraversalEntry::Action::TestHOM:
            if (rz_enabled && visual->getVisData().marker[context_id] != marker)
                RImplementation.HOM.visible(visual->getVisData());
            break;
        }
    }
}

// OP22 (29.11 gamma): один геометрический спуск по корню, затем прежняя последовательность вставки.
void R_dsgraph_structure::add_static_multifrustum(dxRender_Visual* root, const xr_vector<CFrustum>& frustums)
{
    ZoneScoped;

    if (multifrustum_plans.size() < frustums.size())
        multifrustum_plans.resize(frustums.size());

    xr_vector<StaticFrustumPlan> inputs;
    inputs.reserve(frustums.size());
    for (size_t i = 0; i < frustums.size(); ++i)
        inputs.push_back({&frustums[i], &multifrustum_plans[i], frustums[i].getMask(), 0});

    StaticPlanBuilder builder{{}, RImplementation.HOM.Allowed()};
    builder.collect(root, inputs);
    for (const auto& input : inputs)
    {
        apply_static_plan(*input.entries);
        input.entries->clear();
    }
}

// sub-space rendering - main procedure
void R_dsgraph_structure::build_subspace(const IRender_Sector::sector_id_t& start_sector_id, CFrustum& frustum, const Fmatrix& xform, const Fvector& camera_position,
                                        const BOOL add_dynamic, std::optional<StaticTraversalPlan>* lamp_static_plan)
{
    ZoneScoped;

    mapMatrixCount = 0;
    mapNormalCount = 0;

    render_position = camera_position;

    VERIFY(_sector);
    marker++; // !!! critical here

    if (start_sector_id != IRender_Sector::INVALID_SECTOR_ID)
    {
        IRender_Sector* root_sector = sector_portals_structure.Sectors.at(start_sector_id);

        // Traverse sector/portal structure
        PortalTraverser.traverse(root_sector, frustum, camera_position, xform, 0);
    }

    // OP22 (29.11 gamma): кэшируем только отсечение по объёму лампы, по образцу xray-monolith (themrdemonized).
    // SSA, дистанция до камеры, флаги, LOD, выбор шейдера и метки smapvis проверяются заново.
    if (lamp_static_plan)
    {
        if (!lamp_static_plan->has_value())
        {
            ZoneScopedN("build_lamp_static_plan");
            auto& plan = lamp_static_plan->emplace();
            const StaticFrustumPlan input[] = {{&frustum, &plan, frustum.getMask(), 0}};
            StaticPlanBuilder builder{{}, false};
            for (auto* sector : sector_portals_structure.Sectors)
                builder.collect(sector->root(), input);
        }

        ZoneScopedN("apply_lamp_static_plan");
        apply_static_plan(lamp_static_plan->value());
    }
    else
    {
        for (auto* sector : sector_portals_structure.Sectors)
            add_static(sector->root(), frustum, frustum.getMask());
    }

    if (add_dynamic)
    {
        // Traverse object database
        if (max_render_distance > 0)
        {
            g_SpatialSpace->q_sphere(lstRenderables, 0, STYPE_RENDERABLE, render_position, max_render_distance);
        }
        else
        {
            g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, frustum);
        }

        // Determine visibility for dynamic part of scene
        for (const auto spatial : lstRenderables)
        {
            /*if (o.is_main_pass)
            {
                const auto& entity_pos = spatial->spatial_sector_point();
                const auto sector_id = detect_sector(entity_pos);
                spatial->spatial_updatesector(sector_id);
            }*/

            const auto& sector_id = spatial->spatial.sector_id;
            if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
            {
                continue; // disassociated from S/P structure
            }

            const auto* sector = sector_portals_structure.Sectors.at(sector_id);

            if ((spatial->spatial.type & STYPE_RENDERABLE) && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_DYNAMIC))
            {
                // renderable
                IRenderable* renderable = spatial->dcast_Renderable();
                R_ASSERT(renderable);

                // casting is faster then using getVis method
                vis_data& v_orig = renderable->renderable.visual->getVisData();

                if (!renderable->renderable.visual->ignore_optimization && PortalTraverser.frame() == Device.dwFrame) // if portal was updated on this frame
                {
                    Fvector pos;
                    renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    const float distance = Device.vCameraPosition.distance_to(pos);

                    if (distance > 15.f)
                    {
                        if (PortalTraverser.marker() != sector->r_marker)
                            continue; // inactive (untouched) sector
                    }
                }

                if (max_render_distance > 0.f)
                {
                    Fvector pos;
                    renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    if (!renderable->renderable.visual->ignore_optimization && render_position.distance_to(pos) - v_orig.sphere.R / 2 > max_render_distance)
                        continue;
                }

                for (auto& view : sector->r_frustums)
                {
                    if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                        continue;

                    renderable->renderable_Render(context_id, renderable);

                    break; // exit loop on frustums
                }
            }
        }

        if (g_pGameLevel && g_hud)
        {
            if (phase != CRender::PHASE_NORMAL)
            {
                g_hud->Render_SMAP(context_id);
            }
        }
    }
}

void R_dsgraph_structure::reset()
{
    context_id = CHW::INVALID_CONTEXT_ID;

    val_feedback = nullptr;

    lstLODs.clear();
    lstLODgroups.clear();
    lstRenderables.clear();

    for (int i = 0; i < SHADER_PASSES_MAX; ++i)
    {
        mapNormalPasses[0][i].clear();
        mapNormalPasses[1][i].clear();
        mapMatrixPasses[0][i].clear();
        mapMatrixPasses[1][i].clear();
    }

    mapSorted.clear();
    mapDistort.clear();
    mapWater.clear(); // OP22 (SSS 23)

    mapHUD.destroy();
    mapOp22Scope3DLens.destroy(); // OP22 (02.12 scope3d)
    mapHUDSorted.destroy();

    mapWmark.destroy();
    mapEmissive.destroy();
    mapHUDEmissive.destroy();

    mapScopeHUD.destroy();
    mapScopeHUDSorted.destroy();
    mapScopeHUDSorted2.destroy();

    cmd_list.Invalidate();

    main_pass = false;
    max_render_distance = -1.f;
}

void R_dsgraph_structure::load(const xr_vector<CSector::level_sector_data_t>& sectors_data, const xr_vector<CPortal::level_portal_data_t>& portals_data)
{
    sector_portals_structure.load(sectors_data, portals_data);
}

void R_dsgraph_structure::unload()
{
    multifrustum_plans.clear(); // OP22 (29.11 gamma): освобождаем временные списки уровня.
    // OP22 (28.11 perf): после reset освобождаем ёмкость проходов при выгрузке уровня.
    for (u32 i = 0; i < SHADER_PASSES_MAX; ++i)
    {
        mapNormalPasses[0][i].release_cached_nodes();
        mapNormalPasses[1][i].release_cached_nodes();
        mapMatrixPasses[0][i].release_cached_nodes();
        mapMatrixPasses[1][i].release_cached_nodes();
    }
    mapDistort.release_cached_nodes();
    sector_portals_structure.unload();
}
