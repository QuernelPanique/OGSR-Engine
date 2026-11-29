#include "stdafx.h"

#include <DirectXTex.h>
#include "../../xrCore/op22_skins.h"

void fix_texture_name(const char* fn)
{
    char* _ext = strext(fn);
    if (_ext && (0 == _stricmp(_ext, ".tga") || 0 == _stricmp(_ext, ".dds") || 0 == _stricmp(_ext, ".bmp") || 0 == _stricmp(_ext, ".ogm")))
        *_ext = 0;
}

// OP22 (29.11 gamma): выбираем путь DDS до запуска фоновой задачи, сохраняя приоритеты VFS.
bool CRender::texture_find_dds(LPCSTR fRName, string_path& fn)
{
    // validation
    R_ASSERT(fRName && fRName[0]);

    // make file name
    string_path fname;
    xr_strcpy(fname, fRName);
    fix_texture_name(fname);

    LPCSTR op22_a{}; // OP22: текстура из скина ОП (HUD/инвентарь) главнее
    string_path op22_r;
    if (op22_skins::find_texture(fname, op22_a, op22_r) && FS.exist(fn, op22_a, op22_r))
    {
    }
    else if (strstr(fname, "_bump") && !FS.exist(fn, "$game_textures$", fname, ".dds"))
    {
        Msg("! Fallback to default bump map: [%s]", fname);

        if (strstr(fname, "_bump#"))
            R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump#", ".dds"), "ed_dummy_bump#");
        else
            R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump", ".dds"), "ed_dummy_bump");
    }
    else if (!FS.exist(fn, "$level$", fname, ".dds"))
    {
        if (FS.exist(fn, "$game_saves$", fname, ".dds"))
            return false; // Скриншоты в каталоге сейвов могут перезаписываться во время игры.

        if (!FS.exist(fn, "$game_textures$", fname, ".dds"))
        {
            Msg("! Can't find texture [%s]", fname);
            R_ASSERT(FS.exist(fn, "$game_textures$", "ed\\ed_not_existing_texture", ".dds"));
        }
    }
    return true;
}

// OP22 (29.11 gamma): штатная синхронная загрузка пользуется тем же кодом DDS.
ID3DBaseTexture* CRender::texture_load(LPCSTR fRName, u32& ret_msize)
{
    string_path fn;
    texture_find_dds(fRName, fn);
    // Load and get header
    IReader* File = FS.r_open(fn);
    R_ASSERT(File);
    auto* texture = texture_load_dds(fn, *File, ret_msize);
    FS.r_close(File);
    return texture;
}

// OP22 (29.11 gamma): декодирование и создание immutable-ресурса обращаются только к D3D11 device.
ID3DBaseTexture* CRender::texture_load_dds(LPCSTR fn, const IReader& file, u32& ret_msize)
{
#ifdef DEBUG
    Msg("* Loaded: %s[%zu]", fn, file.length());
#endif
    ID3DBaseTexture* pTexture2D{};
    DirectX::TexMetadata IMG{};
    DirectX::DDS_FLAGS dds_flags{DirectX::DDS_FLAGS_PERMISSIVE};
    bool allowFallback = true;

    do
    {
        DirectX::ScratchImage texture{};
        if (const auto hr = LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(file.pointer()), file.length(), dds_flags, &IMG, texture); FAILED(hr))
        {
            Msg("! Failed to load DDS texture from memory: [%s], hr: [%d]", fn, hr);
            break;
        }

        // DirectX requires compressed texture size to be
        // a multiple of 4. Make sure to meet this requirement.
        if (DirectX::IsCompressed(IMG.format))
        {
            IMG.width = (IMG.width + 3u) & ~0x3u;
            IMG.height = (IMG.height + 3u) & ~0x3u;
        }

        const auto hr = CreateTextureEx(HW.pDevice, texture.GetImages(), texture.GetImageCount(), IMG, D3D_USAGE_IMMUTABLE, D3D_BIND_SHADER_RESOURCE, 0, IMG.miscFlags,
                                        DirectX::CREATETEX_DEFAULT, &pTexture2D);

        if (SUCCEEDED(hr))
        {
            // Получилось. Считаем сколько весит текстура и сваливаем.
            ret_msize = texture.GetImages()[0].slicePitch * IMG.arraySize * IMG.depth;
            break;
        }

        if (!allowFallback)
        {
            Msg("! Failed CreateTextureEx: [%s], hr: [%d]", fn, hr);
            break; // Уже была вторая попытка, прекращаем.
        }

        // Помянем, не получилось загрузить текстуру...
        // Давай заново, с конвертацией текстур. Может помочь.
        dds_flags |= DirectX::DDS_FLAGS::DDS_FLAGS_NO_16BPP | DirectX::DDS_FLAGS_FORCE_RGB;
        allowFallback = false;
    } while (true);

    return pTexture2D;
}