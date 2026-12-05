#include "stdafx.h"
#include "../ExoOutfit.h" // OP22
#include "UICellCustomItems.h"
#include "UIInventoryUtilities.h"
#include "../Weapon.h"
#include "UIDragDropListEx.h"

#include "../game_object_space.h"
#include "../script_callback_ex.h"
#include "../script_game_object.h"
#include "../Actor.h"
#include "UIInventoryWnd.h"
#include "UICursor.h"
#include "../op22_options.h" // OP22 (05.12 wicons fit)

#define INV_GRID_WIDTHF 50.0f
#define INV_GRID_HEIGHTF 50.0f

CUIInventoryCellItem::CUIInventoryCellItem(CInventoryItem* itm)
{
    m_pData = (void*)itm;
    itm->m_cell_item = this;

    itm->m_icon_params.set_shader(this);

    m_grid_size.set(itm->GetGridWidth(), itm->GetGridHeight());
    b_auto_drag_childs = true;
}

bool CUIInventoryCellItem::EqualTo(CUICellItem* itm)
{
    CUIInventoryCellItem* ci = smart_cast<CUIInventoryCellItem*>(itm);
    if (!itm)
        return false;

    auto item1 = (CInventoryItem*)m_pData;
    auto item2 = (CInventoryItem*)itm->m_pData;

    if (item1->m_always_ungroupable || item2->m_always_ungroupable)
        return false;
    if (item1->m_flags.test(CInventoryItem::FIUngroupable) || item2->m_flags.test(CInventoryItem::FIUngroupable))
        return false;

    g_actor->callback(GameObject::eUIGroupItems)(item1->object().lua_game_object(), item2->object().lua_game_object());

    auto fl1 = item1->m_flags;
    auto fl2 = item2->m_flags;

    item1->m_flags.set(CInventoryItem::FIUngroupable, false);
    item2->m_flags.set(CInventoryItem::FIUngroupable, false);

    if (fl1.test(CInventoryItem::FIUngroupable) || fl2.test(CInventoryItem::FIUngroupable))
        return false;

    return (fsimilar(object()->GetCondition(), ci->object()->GetCondition(), 0.01f) && (object()->object().cNameSect() == ci->object()->object().cNameSect()));
}

CUIInventoryCellItem::~CUIInventoryCellItem()
{
    if (auto item = object())
        item->m_cell_item = NULL;
}

void CUIInventoryCellItem::OnFocusReceive()
{
    m_selected = true;

    if (auto InvWnd = smart_cast<CUIInventoryWnd*>(this->OwnerList()->GetTop()))
    {
        InvWnd->HideSlotsHighlight();
        InvWnd->ShowSlotsHighlight(object());
    }

    inherited::OnFocusReceive();

    if (object()->object().m_spawned)
    {
        auto script_obj = object()->object().lua_game_object();
        g_actor->callback(GameObject::eCellItemFocus)(script_obj);
    }
}

void CUIInventoryCellItem::OnFocusLost()
{
    m_selected = false;

    if (auto InvWnd = smart_cast<CUIInventoryWnd*>(this->OwnerList()->GetTop()))
    {
        auto CellPos = this->m_pParentList->m_container->PickCell(GetUICursor()->GetCursorPosition());
        if (!this->m_pParentList->m_container->ValidCell(CellPos) || this->m_pParentList->m_container->GetCellAt(CellPos).Empty())
            InvWnd->HideSlotsHighlight();
    }

    inherited::OnFocusLost();

    if (object()->object().m_spawned)
    {
        auto script_obj = object()->object().lua_game_object();
        g_actor->callback(GameObject::eCellItemFocusLost)(script_obj);
    }
}

bool CUIInventoryCellItem::OnMouse(float x, float y, EUIMessages action)
{
    bool r = inherited::OnMouse(x, y, action);

    g_actor->callback(GameObject::eOnCellItemMouse)(object()->object().lua_game_object(), x, y, action);

    return r;
}

CUIDragItem* CUIInventoryCellItem::CreateDragItem()
{
    CUIDragItem* i = inherited::CreateDragItem();
    CUIStatic* s = NULL;
    if (!b_auto_drag_childs)
        return i;

    for (auto it = this->m_ChildWndList.begin(); it != this->m_ChildWndList.end(); ++it)
    {
        if (auto s_child = smart_cast<CUIStatic*>(*it))
        {
            if (Core.Features.test(xrCore::Feature::show_inv_item_condition))
                if (s_child == m_text)
                    continue;

            s = xr_new<CUIStatic>();
            s->SetAutoDelete(true);
            if (s_child->GetShader())
                s->SetShader(s_child->GetShader());

            s->SetWndRect(s_child->GetWndRect());
            s->SetOriginalRect(s_child->GetOriginalRect());

            s->SetStretchTexture(s_child->GetStretchTexture());
            s->SetText(s_child->GetText());

            if (auto text = s_child->GetTextureName())
                s->InitTextureEx(text, s_child->GetShaderName());

            s->SetColor(i->wnd()->GetColor());
            s->SetHeading(i->wnd()->Heading());
            i->wnd()->AttachChild(s);
        }
    }

    return i;
}

void CUIInventoryCellItem::Update()
{
    inherited::Update();
    // OP22: значок аккумулятора, узел ci_exo_charge ОП (cell_item.xml): 15x25, отступ 3, левый верхний угол
    if (auto* exo = smart_cast<CExoOutfit*>(object()))
    {
        if (!m_op22_charged)
        {
            m_op22_charged = xr_new<CUIStatic>();
            m_op22_charged->SetAutoDelete(true);
            AttachChild(m_op22_charged);
            m_op22_charged->InitTexture("ui_hud_icon_exo_charge"); // в ОП "charged", описания такой текстуры нет ни в одном файле
            m_op22_charged->SetStretchTexture(true);
            m_op22_charged->SetWndPos(Fvector2().set(3.f, 3.f));
            m_op22_charged->SetWidth(15.f);
            m_op22_charged->SetHeight(25.f);
        }
        m_op22_charged->Show(exo->op22_has_battery());
    }
    if (Core.Features.test(xrCore::Feature::show_inv_item_condition))
        UpdateConditionProgressBar();
}

CUIAmmoCellItem::CUIAmmoCellItem(CWeaponAmmo* itm) : inherited(itm) {}

bool CUIAmmoCellItem::EqualTo(CUICellItem* itm)
{
    if (!inherited::EqualTo(itm))
        return false;

    CUIAmmoCellItem* ci = smart_cast<CUIAmmoCellItem*>(itm);
    if (!ci)
        return false;

    return ((object()->cNameSect() == ci->object()->cNameSect()));
}

void CUIAmmoCellItem::Update()
{
    inherited::Update();
    UpdateItemText();
}

void CUIAmmoCellItem::UpdateItemText()
{
    {
        u16 total{};
        if (auto* curr_obj = object())
            total = curr_obj->m_boxCurr;

        for (auto* child : m_childs)
            if (auto* _child_obj = smart_cast<CUIAmmoCellItem*>(child))
                if (auto* child_obj = _child_obj->object())
                    total += child_obj->m_boxCurr;

        string32 str;
        sprintf_s(str, "%d", total);

        if (Core.Features.test(xrCore::Feature::show_inv_item_condition))
        {
            m_text->SetText(str);
            m_text->Show(true);
        }
        else
            SetText(str);
    }
}

CUIWeaponCellItem::CUIWeaponCellItem(CWeapon* itm) : inherited(itm)
{
    b_auto_drag_childs = false;
    m_addons[eSilencer] = NULL;
    m_addons[eScope] = NULL;
    m_addons[eLauncher] = NULL;

    m_cell_size.set(INV_GRID_WIDTHF, INV_GRID_HEIGHTF);

    if (itm->SilencerAttachable())
        m_addon_offset[eSilencer].set(object()->GetSilencerX(), object()->GetSilencerY());

    if (itm->ScopeAttachable())
        m_addon_offset[eScope].set(object()->GetScopeX(), object()->GetScopeY());

    if (itm->GrenadeLauncherAttachable())
        m_addon_offset[eLauncher].set(object()->GetGrenadeLauncherX(), object()->GetGrenadeLauncherY());
}

#include "../object_broker.h"
CUIWeaponCellItem::~CUIWeaponCellItem() {}

bool CUIWeaponCellItem::is_scope() { return object()->ScopeAttachable() && object()->IsScopeAttached(); }

bool CUIWeaponCellItem::is_silencer() { return object()->SilencerAttachable() && object()->IsSilencerAttached(); }

bool CUIWeaponCellItem::is_launcher() { return object()->GrenadeLauncherAttachable() && object()->IsGrenadeLauncherAttached(); }

// OP22 (05.12 wicons): иконка обвеса для этого ствола (рендер мировой модели, config\op22_wicons.ltx) и её место;
// нет записи - иконка из секции обвеса и место <обвес>_x/_y ствола, как раньше
Fvector2 CUIWeaponCellItem::op22_AddonIcon(eAddonType t, const shared_str& addon, CIconParams& params)
{
    Fvector2 off = m_addon_offset[t];
    if (!params.op22_LoadAddon(object()->cNameSect(), addon, off))
        params.Load(addon);
    return off;
}

// OP22 (05.12 wicons fit): масштаб и сдвиг иконки так, чтобы рамка ствола и все надетые обвесы поместились в рамку
// (только иконки-рендеры config\op22_wicons.ltx и не повёрнутая ячейка; op22_wicons_fit 0 - как раньше)
void CUIWeaponCellItem::op22_Fit(bool b_rotate)
{
    m_op22_k = 1.f;
    m_op22_t.set(0.f, 0.f);
    CInifile* ini = CIconParams::op22_wicons();
    const shared_str& sect = object()->cNameSect();
    if (!b_rotate && !Heading() && op22_opt("op22_wicons_fit", true) && ini && ini->section_exist(sect) && ini->line_exist(sect, "base"))
    {
        const Ivector2 g = (m_op22_grid_orig.x > 0 && m_op22_grid_orig.y > 0) ? m_op22_grid_orig : m_grid_size;
        const float W = INV_GRID_WIDTHF * g.x, H = INV_GRID_HEIGHTF * g.y;
        float x0 = 0.f, y0 = 0.f, x1 = W, y1 = H;
        auto add = [&](eAddonType t, const shared_str& name) {
            CIconParams p;
            const Fvector2 o = op22_AddonIcon(t, name, p);
            x0 = _min(x0, o.x);
            y0 = _min(y0, o.y);
            x1 = _max(x1, o.x + p.grid_width * INV_GRID_WIDTHF);
            y1 = _max(y1, o.y + p.grid_height * INV_GRID_HEIGHTF);
        };
        if (is_silencer())
            add(eSilencer, object()->GetSilencerName());
        if (is_scope())
            add(eScope, object()->GetScopeName());
        if (is_launcher())
            add(eLauncher, object()->GetGrenadeLauncherName());
        const float k = _min(1.f, _min(W / (x1 - x0), H / (y1 - y0)));
        if (k < 0.995f)
        {
            m_op22_k = k;
            m_op22_t.set((W - (x1 - x0) * k) * 0.5f - x0 * k, (H - (y1 - y0) * k) * 0.5f - y0 * k);
        }
    }
    if (m_op22_k < 1.f)
    {
        if (!m_op22_base)
        {
            m_op22_base = xr_new<CUIStatic>();
            m_op22_base->SetAutoDelete(true);
            AttachChild(m_op22_base, true); // под обвесами и значками
            CIconParams p;
            p.Load(sect);
            p.set_shader(m_op22_base);
        }
        m_op22_base->Show(true);
        op22_PlaceBase(m_op22_base);
        TextureOff();
    }
    else
    {
        if (m_op22_base)
            m_op22_base->Show(false);
        TextureOn();
    }
}

void CUIWeaponCellItem::op22_PlaceBase(CUIStatic* s)
{
    CIconParams p;
    p.Load(object()->cNameSect());
    InitAddon(s, p, Fvector2().set(0.f, 0.f), false);
    s->SetWindowName("wpn_op22_base");
    s->SetTextureColor(GetTextureColor());
}

// OP22 (05.12 wicons): значки поверх иконки ствола (место - как у обвеса, в пикселях клетки 50)
void CUIWeaponCellItem::op22_InitMarks(bool b_vertical)
{
    if (!m_op22_marks_loaded)
    {
        m_op22_marks_loaded = true;
        for (int i = 0; i < 16; ++i)
        {
            string16 key;
            xr_sprintf(key, "mark%d", i);
            op22_Mark m;
            if (!m.params.op22_LoadAddon(object()->cNameSect(), key, m.offset))
                break;
            m.s = xr_new<CUIStatic>();
            m.s->SetAutoDelete(true);
            AttachChild(m.s);
            m.params.set_shader(m.s);
            m_op22_marks.push_back(m);
        }
    }
    for (auto& m : m_op22_marks)
        InitAddon(m.s, m.params, m.offset, b_vertical);
}

void CUIWeaponCellItem::CreateIcon(eAddonType t, CIconParams& params)
{
    if (GetIcon(t))
        return;
    m_addons[t] = xr_new<CUIStatic>();
    m_addons[t]->SetAutoDelete(true);
    AttachChild(m_addons[t]);
    params.set_shader(m_addons[t]);
}

void CUIWeaponCellItem::DestroyIcon(eAddonType t)
{
    DetachChild(m_addons[t]);
    m_addons[t] = NULL;
}

CUIStatic* CUIWeaponCellItem::GetIcon(eAddonType t) { return m_addons[t]; }

void CUIWeaponCellItem::Update()
{
    bool b = Heading();
    inherited::Update();
    bool bForceReInitAddons = (b != Heading());
    {   // OP22 (05.12 wicons fit): сменился набор надетых обвесов - пересчитать вписывание и переставить всё
        const int mask = (is_silencer() ? 1 : 0) | (is_scope() ? 2 : 0) | (is_launcher() ? 4 : 0);
        if (mask != m_op22_mask || bForceReInitAddons)
        {
            const bool first = m_op22_mask < 0;
            m_op22_mask = mask;
            op22_Fit(Heading());
            if (!first)
                bForceReInitAddons = true;
            if (m_op22_marks_loaded)
                op22_InitMarks(Heading());
        }
        if (m_op22_base && m_op22_base->IsShown())
            m_op22_base->SetTextureColor(GetTextureColor());
    }
    if (!m_op22_marks_loaded || bForceReInitAddons) // OP22 (05.12 wicons)
        op22_InitMarks(Heading());

    if (object()->SilencerAttachable())
    {
        if (object()->IsSilencerAttached())
        {
            if (!GetIcon(eSilencer) || bForceReInitAddons)
            {
                CIconParams params;
                const Fvector2 op22_off = op22_AddonIcon(eSilencer, object()->GetSilencerName(), params); // OP22 (05.12 wicons)
                CreateIcon(eSilencer, params);
                InitAddon(GetIcon(eSilencer), params, op22_off, Heading());
            }
        }
        else
        {
            if (m_addons[eSilencer])
                DestroyIcon(eSilencer);
        }
    }

    if (object()->ScopeAttachable())
    {
        if (object()->IsScopeAttached())
        {
            if (!GetIcon(eScope) || bForceReInitAddons)
            {
                CIconParams params;
                const Fvector2 op22_off = op22_AddonIcon(eScope, object()->GetScopeName(), params); // OP22 (05.12 wicons)
                CreateIcon(eScope, params);
                InitAddon(GetIcon(eScope), params, op22_off, Heading());
            }
        }
        else
        {
            if (m_addons[eScope])
                DestroyIcon(eScope);
        }
    }

    if (object()->GrenadeLauncherAttachable())
    {
        if (object()->IsGrenadeLauncherAttached())
        {
            if (!GetIcon(eLauncher) || bForceReInitAddons)
            {
                CIconParams params;
                const Fvector2 op22_off = op22_AddonIcon(eLauncher, object()->GetGrenadeLauncherName(), params); // OP22 (05.12 wicons)
                CreateIcon(eLauncher, params);
                InitAddon(GetIcon(eLauncher), params, op22_off, Heading());
            }
        }
        else
        {
            if (m_addons[eLauncher])
                DestroyIcon(eLauncher);
        }
    }
}

void CUIWeaponCellItem::OnAfterChild(CUIDragDropListEx* parent_list)
{
    const Ivector2& cs = parent_list->CellSize();
    m_cell_size.set((float)cs.x, (float)cs.y);
    CUIStatic* s_silencer = is_silencer() ? GetIcon(eSilencer) : NULL;
    CUIStatic* s_scope = is_scope() ? GetIcon(eScope) : NULL;
    CUIStatic* s_launcher = is_launcher() ? GetIcon(eLauncher) : NULL;

    op22_Fit(parent_list->GetVerticalPlacement()); // OP22 (05.12 wicons fit)
    InitAllAddons(s_silencer, s_scope, s_launcher, parent_list->GetVerticalPlacement());
    op22_InitMarks(parent_list->GetVerticalPlacement()); // OP22 (05.12 wicons)
}

void CUIWeaponCellItem::InitAllAddons(CUIStatic* s_silencer, CUIStatic* s_scope, CUIStatic* s_launcher, bool b_vertical)
{
    CIconParams params;

    if (s_silencer)
    {
        const Fvector2 op22_off = op22_AddonIcon(eSilencer, object()->GetSilencerName(), params); // OP22 (05.12 wicons)
        params.set_shader(s_silencer);
        InitAddon(s_silencer, params, op22_off, b_vertical);
    }
    if (s_scope)
    {
        const Fvector2 op22_off = op22_AddonIcon(eScope, object()->GetScopeName(), params); // OP22 (05.12 wicons)
        params.set_shader(s_scope);
        InitAddon(s_scope, params, op22_off, b_vertical);
    }
    if (s_launcher)
    {
        const Fvector2 op22_off = op22_AddonIcon(eLauncher, object()->GetGrenadeLauncherName(), params); // OP22 (05.12 wicons)
        params.set_shader(s_launcher);
        InitAddon(s_launcher, params, op22_off, b_vertical);
    }
}

void CUIWeaponCellItem::InitAddon(CUIStatic* s, CIconParams& params, Fvector2 addon_offset, bool b_rotate)
{
    Fvector2 base_scale;
    Fvector2 inventory_size;
    Fvector2 expected_size;
    static int method = 1;

    inventory_size.x = INV_GRID_WIDTHF * m_grid_size.x;
    inventory_size.y = INV_GRID_HEIGHTF * m_grid_size.y;

    expected_size.x = m_cell_size.x * m_grid_size.x; // vert: cell_size = 40x50, grid_size = 5x2
    expected_size.y = m_cell_size.y * m_grid_size.y;
    if (Heading())
    { // h = 250, w = 80, i.x = 300, i.y = 100
        if (1 == method)
        {
            expected_size.x = m_cell_size.y * m_grid_size.x;
            expected_size.y = m_cell_size.x * m_grid_size.y;
        }
        if (2 == method)
        {
            expected_size.x = m_cell_size.y * m_grid_size.y;
            expected_size.y = m_cell_size.x * m_grid_size.x;
        }

        base_scale.x = GetHeight() / inventory_size.x;
        base_scale.y = GetWidth() / inventory_size.y;
    }
    else
    {
        base_scale.x = GetWidth() / inventory_size.x;
        base_scale.y = GetHeight() / inventory_size.y;
    }

    if (method > 0)
    {
        base_scale.x = expected_size.x / inventory_size.x;
        base_scale.y = expected_size.y / inventory_size.y;
    }

    // OP22 (05.12 wicons): предмет вписан в слот (adjust_cells): сетка растянута на слот, окно уменьшено с сохранением
    // пропорций - масштаб обвесов/значков от фактического окна и исходной сетки ствола, иначе в слоте всё съезжает
    if (m_op22_grid_orig.x > 0 && m_op22_grid_orig.y > 0 && !Heading() && !b_rotate)
    {
        base_scale.x = GetWidth() / (INV_GRID_WIDTHF * m_op22_grid_orig.x);
        base_scale.y = GetHeight() / (INV_GRID_HEIGHTF * m_op22_grid_orig.y);
    }

    Fvector2 cell_size;
    cell_size.x = params.grid_width * INV_GRID_WIDTHF;
    cell_size.y = params.grid_height * INV_GRID_HEIGHTF;
    if (m_op22_k < 1.f && !b_rotate) // OP22 (05.12 wicons fit): та же рамка, что у ствола (op22_Fit)
    {
        cell_size.mul(m_op22_k);
        addon_offset.mul(m_op22_k).add(m_op22_t);
    }
    cell_size.mul(base_scale);

    if (b_rotate)
    {
        s->SetWndSize(Fvector2().set(cell_size.y, cell_size.x));
        Fvector2 new_offset;
        new_offset.x = addon_offset.y * base_scale.x;
        new_offset.y = GetHeight() - addon_offset.x * base_scale.x - cell_size.x;
        addon_offset = new_offset;
        addon_offset.x *= UI()->get_current_kx();
    }
    else
    {
        s->SetWndSize(cell_size);
        addon_offset.mul(base_scale);
    }
    s->SetWndPos(addon_offset);
    s->SetStretchTexture(true);

    s->EnableHeading(b_rotate);

    if (b_rotate)
    {
        s->SetHeading(GetHeading());
        Fvector2 offs;
        offs.set(0.0f, s->GetWndSize().y);
        s->SetHeadingPivot(Fvector2().set(0.0f, 0.0f), /*Fvector2().set(0.0f,0.0f)*/ offs, true);
    }

    s->SetWindowName("wpn_addon");
}

CUIStatic* MakeAddonStatic(CUIDragItem* i, CIconParams& params)
{
    CUIStatic* s = xr_new<CUIStatic>();
    params.set_shader(s);
    s->SetAutoDelete(true);
    s->SetColor(i->wnd()->GetColor());
    i->wnd()->AttachChild(s);
    return s;
}

CUIDragItem* CUIWeaponCellItem::CreateDragItem()
{
    CUIDragItem* i = inherited::CreateDragItem();

    CIconParams params;

    CUIStatic* s_silencer = nullptr;
    CUIStatic* s_scope = nullptr;
    CUIStatic* s_launcher = nullptr;

    if (GetIcon(eSilencer))
    {
        op22_AddonIcon(eSilencer, object()->GetSilencerName(), params); // OP22 (05.12 wicons)
        s_silencer = MakeAddonStatic(i, params);
    }

    if (GetIcon(eScope))
    {
        op22_AddonIcon(eScope, object()->GetScopeName(), params); // OP22 (05.12 wicons)
        s_scope = MakeAddonStatic(i, params);
    }

    if (GetIcon(eLauncher))
    {
        op22_AddonIcon(eLauncher, object()->GetGrenadeLauncherName(), params); // OP22 (05.12 wicons)
        s_launcher = MakeAddonStatic(i, params);
    }

    /*
    CUIStatic* s_silencer = GetIcon(eSilencer) ? MakeAddonStatic(i, params) : NULL;
    CUIStatic* s_scope = GetIcon(eScope) ? MakeAddonStatic(i, params) : NULL;
    CUIStatic* s_launcher = GetIcon(eLauncher) ? MakeAddonStatic(i, params) : NULL;
    */

    if (Heading())
        m_cell_size.set(m_cell_size.y, m_cell_size.x); // swap before
    if (m_op22_k < 1.f && !Heading()) // OP22 (05.12 wicons fit): уменьшенная иконка и при перетаскивании
    {
        CIconParams bp;
        bp.Load(object()->cNameSect());
        CUIStatic* bs = xr_new<CUIStatic>();
        bp.set_shader(bs);
        bs->SetAutoDelete(true);
        i->wnd()->AttachChild(bs, true);
        op22_PlaceBase(bs);
        bs->SetColor(i->wnd()->GetColor());
        i->wnd()->TextureOff();
    }
    InitAllAddons(s_silencer, s_scope, s_launcher, false);
    if (!m_op22_marks_loaded) // OP22 (05.12 wicons): значки и на перетаскиваемой иконке
        op22_InitMarks(Heading());
    for (auto& m : m_op22_marks)
    {
        CUIStatic* ms = MakeAddonStatic(i, m.params);
        InitAddon(ms, m.params, m.offset, false);
    }
    if (Heading())
        m_cell_size.set(m_cell_size.y, m_cell_size.x); // swap after

    return i;
}

bool CUIWeaponCellItem::EqualTo(CUICellItem* itm)
{
    if (!inherited::EqualTo(itm))
        return false;

    CUIWeaponCellItem* ci = smart_cast<CUIWeaponCellItem*>(itm);
    if (!ci)
        return false;

    bool b_addons = ((object()->GetAddonsState() == ci->object()->GetAddonsState()));
    bool b_place = ((object()->m_eItemPlace == ci->object()->m_eItemPlace));

    return b_addons && b_place;
}
