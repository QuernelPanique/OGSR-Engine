#pragma once
#include "UIStatic.h"
#include "../UIStaticItem.h"

class CIconParams
{
    bool loaded{};

public:
    int icon_group{};
    float grid_x{}, grid_y{}, grid_width{}, grid_height{};
    bool show_condition{};
    int op22_ui_show_condition{-1}; // OP22: ключ ОП ui_show_condition, -1 - нет ключа
    shared_str name{}, section{};

    CIconParams() = default;
    CIconParams(const shared_str& section) { Load(section); }

    void Load(const shared_str& item_section);
    // OP22 (05.12 wicons): иконки стволов рендером мировых моделей - config\op22_wicons.ltx (нет файла/записи - как раньше)
    static CInifile* op22_wicons();
    void op22_LoadFrom(CInifile* ini, const shared_str& icon_sect, const shared_str& item_section);
    bool op22_LoadAddon(const shared_str& item_section, const shared_str& addon, Fvector2& offset);
    ui_shader& get_shader() const;
    Frect& original_rect() const;
    void set_shader(CUIStatic*);
    void set_shader(CUIStaticItem*);
    // OP22: HD-иконки (атлас x2 страницами ui\op22_icons_<группа>_<страница>): страница и область в ней, есть ли страница
    int op22_page() const;
    Frect op22_tex_rect() const;
    bool op22_hd() const;
};
