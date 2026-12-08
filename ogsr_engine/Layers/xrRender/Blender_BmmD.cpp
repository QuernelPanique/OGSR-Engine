// BlenderDefault.cpp: implementation of the CBlender_BmmD class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "uber_deffer.h"
#include "blender_BmmD.h"
#include "DetailManager.h"
#include <array>

namespace
{
// OP22: bind each material's cleaned maps only while its level has 3D relief.
struct GroundReliefSetup final : R_constant_setup
{
    unsigned mask = 0;

    void setup(CBackend& cmd_list, R_constant* constant) override
    {
        const auto* details = RImplementation.Details;
        const bool active = psDeviceFlags.is(rsDetails) && details && details->HasGroundRelief();
        cmd_list.set_c(constant, active ? float(mask) : 0.f, 0.f, 0.f, 0.f);
    }
};

bool groundReliefTexture(string256& replacement, LPCSTR name, LPCSTR suffix)
{
    constexpr char prefix[] = "cp22\\ground_relief\\";
    if (sizeof(prefix) + strlen(name) + strlen(suffix) > sizeof(replacement))
        return false;
    strconcat(sizeof(replacement), replacement, prefix, name, suffix);
    string_path filename;
    return FS.exist(filename, "$game_textures$", replacement, ".dds") != nullptr;
}

void bindGroundRelief(CBlender_Compile& C, const std::array<LPCSTR, 4>& detail)
{
    constexpr LPCSTR colorSlots[]{"s_relief_color_r", "s_relief_color_g", "s_relief_color_b", "s_relief_color_a"};
    constexpr LPCSTR normalSlots[]{"s_relief_normal_r", "s_relief_normal_g", "s_relief_normal_b", "s_relief_normal_a"};
    constexpr LPCSTR heightSlots[]{"s_relief_height_r", "s_relief_height_g", "s_relief_height_b", "s_relief_height_a"};
    unsigned mask = 0;
    string256 cleaned;
    if (groundReliefTexture(cleaned, C.L_textures[0].c_str(), ""))
    {
        C.r_dx10Texture("s_relief_base", cleaned);
        mask |= 16;
    }
    for (unsigned index = 0; index < detail.size(); ++index)
    {
        const auto name = detail[index];
        if (!groundReliefTexture(cleaned, name, ""))
            continue;
        mask |= 1u << index;
        C.r_dx10Texture(colorSlots[index], cleaned);
        if (!groundReliefTexture(cleaned, name, "_bump"))
            strconcat(sizeof(cleaned), cleaned, name, "_bump");
        C.r_dx10Texture(normalSlots[index], cleaned);
        if (ps_op22_terrain_height)
        {
            if (!groundReliefTexture(cleaned, name, "_bump#"))
            {
                strconcat(sizeof(cleaned), cleaned, name, "_bump#");
                string_path filename;
                if (!FS.exist(filename, "$game_textures$", cleaned, ".dds"))
                    groundReliefTexture(cleaned, name, "");
            }
            C.r_dx10Texture(heightSlots[index], cleaned);
        }
    }

    static auto masks = [] {
        std::array<GroundReliefSetup, 32> values;
        for (unsigned index = 0; index < values.size(); ++index)
            values[index].mask = index;
        return values;
    }();
    C.r_Constant("op22_ground_relief_mask", &masks[mask]);
}
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CBlender_BmmD::CBlender_BmmD()
{
    description.CLS = B_BmmD;
    xr_strcpy(oT2_Name, "$null");

    description.version = 3;
    xr_strcpy(oR_Name, "detail\\detail_grnd_grass"); //"$null");
    xr_strcpy(oG_Name, "detail\\detail_grnd_asphalt"); //"$null");
    xr_strcpy(oB_Name, "detail\\detail_grnd_earth"); //"$null");
    xr_strcpy(oA_Name, "detail\\detail_grnd_yantar"); //"$null");
}

CBlender_BmmD::~CBlender_BmmD() {}

void CBlender_BmmD::Save(IWriter& fs)
{
    IBlenderXr::Save(fs);
    xrPWRITE_MARKER(fs, "Detail map");
    xrPWRITE_PROP(fs, "Name", xrPID_TEXTURE, oT2_Name);
    string64 oT2_xform; // xform for secondary texture
    xrPWRITE_PROP(fs, "Transform", xrPID_MATRIX, oT2_xform);
    xrPWRITE_PROP(fs, "R2-R", xrPID_TEXTURE, oR_Name);
    xrPWRITE_PROP(fs, "R2-G", xrPID_TEXTURE, oG_Name);
    xrPWRITE_PROP(fs, "R2-B", xrPID_TEXTURE, oB_Name);
    xrPWRITE_PROP(fs, "R2-A", xrPID_TEXTURE, oA_Name);
}

void CBlender_BmmD::Load(IReader& fs, u16 version)
{
    IBlenderXr::Load(fs, version);
    string64 oT2_xform; // xform for secondary texture
    if (version < 3)
    {
        xrPREAD_MARKER(fs);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oT2_Name);
        xrPREAD_PROP(fs, xrPID_MATRIX, oT2_xform);
    }
    else
    {
        xrPREAD_MARKER(fs);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oT2_Name);
        xrPREAD_PROP(fs, xrPID_MATRIX, oT2_xform);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oR_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oG_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oB_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oA_Name);
    }
}

void CBlender_BmmD::SaveIni(CInifile* ini_file, LPCSTR section)
{
    IBlenderXr::SaveIni(ini_file, section);

    ini_file->w_string(section, "detail_name", oT2_Name);
    ini_file->w_string(section, "r2_r", oR_Name);
    ini_file->w_string(section, "r2_g", oG_Name);
    ini_file->w_string(section, "r2_b", oB_Name);
    ini_file->w_string(section, "r2_a", oA_Name);
}

void CBlender_BmmD::LoadIni(CInifile* ini_file, LPCSTR section)
{
    IBlenderXr::LoadIni(ini_file, section);

    strcpy_s(oT2_Name, ini_file->r_string(section, "detail_name"));
    strcpy_s(oR_Name, ini_file->r_string(section, "r2_r"));
    strcpy_s(oG_Name, ini_file->r_string(section, "r2_g"));
    strcpy_s(oB_Name, ini_file->r_string(section, "r2_b"));
    strcpy_s(oA_Name, ini_file->r_string(section, "r2_a"));
}

//////////////////////////////////////////////////////////////////////////
// R3
//////////////////////////////////////////////////////////////////////////
void CBlender_BmmD::Compile(CBlender_Compile& C)
{
    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_TERRAIN_PARALLAX))
    {
        CompileOLD(C);
        return;
    }

    IBlender::Compile(C);

    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer
        string256 mask;
        strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_mask");

        uber_deffer(C, true, "terrain", "terrain_high", false, oT2_Name[0] ? oT2_Name : 0);

        C.r_dx10Texture("s_mask", mask);
        C.r_dx10Texture("s_dt_r", oR_Name);
        C.r_dx10Texture("s_dt_g", oG_Name);
        C.r_dx10Texture("s_dt_b", oB_Name);
        C.r_dx10Texture("s_dt_a", oA_Name);
        C.r_dx10Texture("s_dn_r", strconcat(sizeof(mask), mask, oR_Name, "_bump"));
        C.r_dx10Texture("s_dn_g", strconcat(sizeof(mask), mask, oG_Name, "_bump"));
        C.r_dx10Texture("s_dn_b", strconcat(sizeof(mask), mask, oB_Name, "_bump"));
        C.r_dx10Texture("s_dn_a", strconcat(sizeof(mask), mask, oA_Name, "_bump"));
        C.r_dx10Texture("s_puddles_mask", strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_puddles_mask"));
        C.r_dx10Texture("s_puddles_perlin", "fx\\puddles_perlin");
        C.r_dx10Texture("s_puddles_normal", "fx\\water_normal");
        C.r_dx10Texture("s_rainsplash", "fx\\water_sbumpvolume");

        // OP22 (как s_height_* Terrain Upgrade SSS 23): высоты деталей для параллакса - альфа _bump# (так хранит высоту
        // X-Ray); у цветных текстур деталей ОП альфа = 255 (плоско). Нет _bump# - цветная, как раньше.
        if (ps_op22_terrain_height)
        {
            const auto height_tex = [&](LPCSTR name, LPCSTR slot) {
                string256 hname;
                strconcat(sizeof(hname), hname, name, "_bump#");
                string_path fn;
                C.r_dx10Texture(slot, FS.exist(fn, "$game_textures$", hname, ".dds") ? hname : name);
            };
            height_tex(oR_Name, "s_height_r");
            height_tex(oG_Name, "s_height_g");
            height_tex(oB_Name, "s_height_b");
            height_tex(oA_Name, "s_height_a");
        }
        bindGroundRelief(C, {oR_Name, oG_Name, oB_Name, oA_Name});

        C.r_dx10Sampler("smp_base");
        C.r_dx10Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);
        C.r_End();
        break;
    case SE_R2_NORMAL_LQ: // deffer
        uber_deffer(C, false, "base", "impl", false, oT2_Name[0] ? oT2_Name : nullptr, true);
        C.r_dx10Texture("s_lmap", C.L_textures[1]);
        C.r_dx10Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);

        C.r_End();
        break;
    case SE_R2_SHADOW: // smap
    case SE_R2_SHADOW_LIGHTS:
        C.r_Pass("shadow_direct_terrain", "shadow_direct_base", FALSE, TRUE, TRUE, FALSE);
        C.r_dx10Texture("s_base", C.L_textures[0]);
        C.r_dx10Sampler("smp_base");
        C.r_dx10Sampler("smp_linear");
        C.r_ColorWriteEnable(false, false, false, false);
        if (ps_r2_ls_flags.test(C.iElement == SE_R2_SHADOW_LIGHTS ? R2FLAG_SMAP_LIGHTS_2SIDE : R2FLAG_SMAP_2SIDE))
            C.r_CullMode(D3DCULL_NONE);
        C.r_End();
        break;
    }
}

void CBlender_BmmD::CompileOLD(CBlender_Compile& C)
{
    IBlender::Compile(C);
    // codepath is the same, only the shaders differ
    // ***only pixel shaders differ***
    string256 mask;
    strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_mask");
    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer
        uber_deffer(C, true, "impl", "impl", false, oT2_Name[0] ? oT2_Name : nullptr, true);

        C.r_dx10Texture("s_mask", mask);
        C.r_dx10Texture("s_lmap", C.L_textures[1]);

        C.r_dx10Texture("s_dt_r", oR_Name);
        C.r_dx10Texture("s_dt_g", oG_Name);
        C.r_dx10Texture("s_dt_b", oB_Name);
        C.r_dx10Texture("s_dt_a", oA_Name);

        C.r_dx10Texture("s_dn_r", strconcat(sizeof(mask), mask, oR_Name, "_bump"));
        C.r_dx10Texture("s_dn_g", strconcat(sizeof(mask), mask, oG_Name, "_bump"));
        C.r_dx10Texture("s_dn_b", strconcat(sizeof(mask), mask, oB_Name, "_bump"));
        C.r_dx10Texture("s_dn_a", strconcat(sizeof(mask), mask, oA_Name, "_bump"));
        /*
        C.r_dx10Texture("s_dnE_r", strconcat(sizeof(mask), mask, oR_Name, "_bump#"));
        C.r_dx10Texture("s_dnE_g", strconcat(sizeof(mask), mask, oG_Name, "_bump#"));
        C.r_dx10Texture("s_dnE_b", strconcat(sizeof(mask), mask, oB_Name, "_bump#"));
        C.r_dx10Texture("s_dnE_a", strconcat(sizeof(mask), mask, oA_Name, "_bump#"));
        */
        C.r_dx10Texture("s_puddles_normal", "fx\\water_normal");
        C.r_dx10Texture("s_puddles_perlin", "fx\\puddles_perlin");
        C.r_dx10Texture("s_puddles_mask", strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_puddles_mask"));
        C.r_dx10Texture("s_rainsplash", "fx\\water_sbumpvolume");

        C.r_dx10Sampler("smp_base");
        C.r_dx10Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);

        C.r_End();
        break;
    case SE_R2_NORMAL_LQ: // deffer
        uber_deffer(C, false, "base", "impl", false, oT2_Name[0] ? oT2_Name : nullptr, true);
        C.r_dx10Texture("s_lmap", C.L_textures[1]);
        C.r_dx10Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);

        C.r_End();
        break;
    case SE_R2_SHADOW: // smap
    case SE_R2_SHADOW_LIGHTS:
        C.r_Pass("shadow_direct_base", "dumb", FALSE, TRUE, TRUE, FALSE);
        C.r_dx10Texture("s_base", C.L_textures[0]);
        C.r_dx10Sampler("smp_base");
        C.r_dx10Sampler("smp_linear");
        C.r_ColorWriteEnable(false, false, false, false);
        if (ps_r2_ls_flags.test(C.iElement == SE_R2_SHADOW_LIGHTS ? R2FLAG_SMAP_LIGHTS_2SIDE : R2FLAG_SMAP_2SIDE))
            C.r_CullMode(D3DCULL_NONE);
        C.r_End();
        break;
    }
}
