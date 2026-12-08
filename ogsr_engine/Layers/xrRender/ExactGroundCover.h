#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// OP22: little-endian v1 view of the offline UV anchors. The open chunk reader owns the bytes.
namespace op22::cover
{
using Word = std::uint32_t;
struct Anchor
{
    Word model;
    float x,y,z,yaw,nx,ny,nz,sx,sy,sz;
};
static_assert(sizeof(Anchor) == 44);

struct View
{
    const unsigned char* models{};
    const unsigned char* offsets{};
    const unsigned char* anchors{};
    Word model_count{};
    Word instance_count{};
    static Word word(const unsigned char* bytes, size_t i)
    {
        Word value;
        std::memcpy(&value, bytes + i * 4, 4);
        return value;
    }
    Anchor read(Word i) const
    {
        Anchor a;
        std::memcpy(&a, anchors + size_t(i)*sizeof(a), sizeof(a));
        return a;
    }
    template<class ValidModel>
    bool open(const void* data, size_t length, Word width, Word height, int ox, int oz, float cell_size, size_t max_models, ValidModel valid)
    {
        *this = {};
        const auto* p = static_cast<const unsigned char*>(data);
        if (length < 16 || word(p,0) != 1) return false;
        const Word cells=word(p,1), nm=word(p,2), count=word(p,3);
        if (nm > max_models || std::uint64_t(width)*height != cells ||
            length != 20ull + 4ull*nm + 4ull*cells + sizeof(Anchor)*std::uint64_t(count)) return false;
        View v;
        v.models=p+16;
        v.model_count=nm;
        v.instance_count=count;
        v.offsets=v.models+size_t(nm)*4;
        v.anchors=v.offsets+(size_t(cells)+1)*4;
        if (word(v.offsets,0)!=0 || word(v.offsets,cells)!=count) return false;
        for (Word i=0;i<nm;++i)
            if (!valid(word(v.models,i))) return false;
        Word start=0;
        for (Word cell=0;cell<cells;++cell)
        {
            const Word end=word(v.offsets,size_t(cell)+1);
            if (end<start || end>count) return false;
            for (;start<end;++start)
            {
                const Anchor a=v.read(start);
                const float n2=a.nx*a.nx+a.ny*a.ny+a.nz*a.nz;
                if (a.model>=nm || !std::isfinite(a.y) || !std::isfinite(a.yaw) ||
                    !(a.ny>0 && n2>=.998f && n2<=1.002f) ||
                    !(a.sx>0 && a.sy>0 && a.sz>0) ||
                    !std::isfinite(a.sx) || !std::isfinite(a.sy) || !std::isfinite(a.sz) ||
                    std::floor(double(a.x)/cell_size)+ox != cell%width ||
                    std::floor(double(a.z)/cell_size)+oz != cell/width) return false;
            }
        }
        *this=v;
        return true;
    }
};

inline Word bound(double world, int offset, float cell_size, Word limit, int upper)
{
    return static_cast<Word>(std::clamp(std::floor(world/cell_size)+offset+upper, 0., double(limit)));
}

template<class Visit>
void nearby(const View& v, Word width, Word height, int ox, int oz, float cell_size,
            float x, float y, float z, Visit visit)
{
    if (!v.models || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    const auto left=bound(double(x)-22,ox,cell_size,width,0), right=bound(double(x)+22,ox,cell_size,width,1);
    const auto top=bound(double(z)-22,oz,cell_size,height,0), bottom=bound(double(z)+22,oz,cell_size,height,1);
    for (Word row=top;row<bottom;++row)
        for (Word col=left;col<right;++col)
        {
            const size_t cell=size_t(row)*width+col;
            const Word end=View::word(v.offsets,cell+1);
            for (Word i=View::word(v.offsets,cell);i<end;++i)
            {
                const Anchor a=v.read(i);
                const float dx=a.x-x, dy=a.y-y, dz=a.z-z;
                const float d2=dx*dx+dy*dy+dz*dz;
                if (d2<484.f) visit(cell,a,std::min(1.f,(484.f-d2)/228.f));
            }
        }
}
}
