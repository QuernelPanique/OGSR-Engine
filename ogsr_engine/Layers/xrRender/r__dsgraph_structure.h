#pragma once

#include "../../xr_3da/render.h"
#include "../../xrcdb/ispatial.h"

#include "r__dsgraph_types.h"
#include "r__sector.h"
#include "SectorPortalStructure.h"

#include <optional>

struct vis_data;

//////////////////////////////////////////////////////////////////////////
// feedback	for receiving visuals										//
//////////////////////////////////////////////////////////////////////////
class R_feedback
{
public:
    virtual void feedback_callback(dxRender_Visual* V) = 0;
};

// OP22 (29.11 gamma): результат геометрического спуска, проверки и вставка остаются на текущий кадр.
struct StaticTraversalEntry
{
    enum class Action : u8 { AddLeafs, VisitHierarchy, TestHOM };

    dxRender_Visual* visual;
    size_t subtree_end;
    Action action;
    bool check_rz;
};

using StaticTraversalPlan = xr_vector<StaticTraversalEntry>;

//////////////////////////////////////////////////////////////////////////
// common part of interface implementation for all D3D renderers		//
//////////////////////////////////////////////////////////////////////////
class R_dsgraph_structure
{
public:

    R_feedback* val_feedback{}; // feedback for geometry being rendered
    u32 val_feedback_breakp{}; // breakpoint

    u32 phase{};
    u32 marker{};

    bool pmask[2]; // deferred + forward
    bool pmask_wmark;

    bool main_pass{};

    Fvector render_position{};
    float max_render_distance{-1.f};
    float smap_min_radius{0.f}; // OP22: статика меньше этого радиуса не попадает в построение (дальний каскад солнца)

public:
    // Dynamic scene graph
    u32 mapNormalCount{};
    R_dsgraph::mapNormalPasses_T mapNormalPasses[2]; // 2==(priority/2)
    u32 mapMatrixCount{};
    R_dsgraph::mapMatrixPasses_T mapMatrixPasses[2];

    R_dsgraph::mapSorted_T mapSorted;
    R_dsgraph::mapSortedLarge_T mapDistort;

    R_dsgraph::mapSorted_T mapHUD;
    R_dsgraph::mapSorted_T mapOp22Scope3DLens; // OP22 (02.12 scope3d) HUD disk after opaque depths.
    static constexpr u32 op22_scope3d_stencil_bit = 0x80; // OP22 (02.12 scope3d) Reserved within the pilot HUD pass.
    R_dsgraph::mapSorted_T mapHUDSorted;
    R_dsgraph::mapSorted_T mapHUDEmissive;

    R_dsgraph::mapSorted_T mapScopeHUD;
    R_dsgraph::mapSorted_T mapScopeHUDSorted, mapScopeHUDSorted2;

    R_dsgraph::mapSorted_T mapWmark; // sorted
    R_dsgraph::mapSorted_T mapEmissive;
    R_dsgraph::mapSorted_T mapWater; // OP22 (SSS 23): обычная вода (effects_water), рисуется в phase_combine
    xr_vector<R_dsgraph::_MatrixItemS> waterItems; // OP22: рабочий список для обхода mapWater

    // Runtime structures
    xr_vector<R_dsgraph::_LodItem> lstLODs;
    xr_vector<R_dsgraph::mapNormal_T::const_iterator> normalSorted;

    xr_vector<ISpatial*> lstRenderables;

    xr_vector<int> lstLODgroups;

    CBackend cmd_list{};

    SectorPortalStructure sector_portals_structure;
    
    CPortalTraverser PortalTraverser;

    u32 context_id{CHW::INVALID_CONTEXT_ID};

    u32 counter_S{};
    size_t op22_static_root_entries{}; // OP22 (29.11 gamma): входы в корни основного прохода за кадр.

private:
    // OP22 (29.11 gamma): временные списки фрустумов сохраняют ёмкость между кадрами.
    xr_vector<StaticTraversalPlan> multifrustum_plans;
    bool static_node_visible(dxRender_Visual* visual, vis_data& vis);
    void apply_static_plan(const StaticTraversalPlan& plan);

public:
    void set_Feedback(R_feedback* V, u32 id)
    {
        val_feedback = V;
        val_feedback_breakp = id;
    }

    void get_Counters(u32& s) const
    {
        s = counter_S;
    }
    void clear_Counters() { counter_S = 0; }

public:
    R_dsgraph_structure()
    {
        val_feedback = nullptr;
        val_feedback_breakp = 0;
        marker = 0;
        r_pmask(true, true);
    }

    void reset();

    void r_pmask(const bool deferred, const bool forward, const bool wallmarks = false)
    {
        pmask[0] = deferred;
        pmask[1] = forward;
        pmask_wmark = wallmarks;
    }

    void load(const xr_vector<CSector::level_sector_data_t>& sectors, const xr_vector<CPortal::level_portal_data_t>& portals);
    void unload();

    void add_static(dxRender_Visual* pVisual, const CFrustum& view, u32 planes);
    void add_static_multifrustum(dxRender_Visual* root, const xr_vector<CFrustum>& frustums); // OP22 (29.11 gamma): общий спуск по сектору.
    void add_leafs_static(dxRender_Visual* pVisual); // if detected node's full visibility

    void add_leafs_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform); // if detected node's full visibility

    void r_dsgraph_insert_static(dxRender_Visual* pVisual);
    void r_dsgraph_insert_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform, Fvector& center);

    void r_dsgraph_render_graph_static(const u32 _priority, const bool skip_tree_branches = false);
    void r_dsgraph_render_graph_dynamic(u32 _priority);

    void r_dsgraph_render_graph(const u32 _priority, const bool skip_tree_branches = false);
    void r_dsgraph_render_hud();
    void r_dsgraph_render_op22_scope3d_depth(); // OP22 (02.12 scope3d) Keep the opaque HUD queue for the color pass.
    void r_dsgraph_render_op22_scope3d_mask(); // OP22 (02.12 scope3d)
    void r_dsgraph_render_op22_scope3d_hud(); // OP22 (02.12 scope3d) Draw opaque HUD around the stamped aperture.
    void r_dsgraph_render_hud_scope_depth();
    void r_dsgraph_render_hud_ui();
    void r_dsgraph_render_lods();
    void r_dsgraph_render_sorted();
    void r_dsgraph_render_scope_sorted(const bool upscaled);
    void r_dsgraph_render_emissive(bool clear);
    void r_dsgraph_render_wmarks();
    void r_dsgraph_render_distort();
    // OP22 (SSS 23): вода своим элементом шейдера (se = nullptr - элемент самой воды), setup - константы на каждый объект
    void r_dsgraph_render_water(ShaderElement* se, const std::function<void(CBackend&)>& setup);

    // OP22 (29.11 gamma): неподвижная лампа может переиспользовать результат отсечения её фрустумом.
    void build_subspace(const IRender_Sector::sector_id_t& start_sector_id, CFrustum& frustum, const Fmatrix& xform, const Fvector& camera_position, BOOL add_dynamic,
                        std::optional<StaticTraversalPlan>* lamp_static_plan = nullptr);
};

extern float r_ssaDISCARD;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

ICF float calcLOD(const float ssa) { return _sqrt(clampr((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.01f, 1.f)); }
