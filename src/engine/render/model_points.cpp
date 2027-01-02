#include "engine/render/model_points.h"
#include <cstring>

std::vector<char> readBack(ID3D11DeviceContext* x, ID3D11Buffer* b) {
    std::vector<char> r;
    if (!b) return r;
    D3D11_BUFFER_DESC d;
    b->GetDesc(&d);
    const CD3D11_BUFFER_DESC as(d.ByteWidth, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    P<ID3D11Device> dev;
    P<ID3D11Buffer> copy;
    x->GetDevice(&dev);
    if (FAILED(dev->CreateBuffer(&as, nullptr, &copy))) return r;
    x->CopyResource(copy.Get(), b);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(x->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return r;
    r.assign(static_cast<const char*>(m.pData), static_cast<const char*>(m.pData) + d.ByteWidth);
    x->Unmap(copy.Get(), 0);
    return r;
}

std::vector<SkinPoint> pointsOf(ID3D11DeviceContext* x, const Model& m, float cell) {
    constexpr size_t kVertex = 52;  // as readModel sends it
    const std::vector<char> v = readBack(x, m.vb.Get()), i = readBack(x, m.ib.Get());
    const bool isBody = m.bone("Head") >= 0 && m.largest.z - m.smallest.z > 100;
    SkinSampler sampler = isBody ? SkinSampler(cell, cell * .63f, m.smallest.z + (m.largest.z - m.smallest.z) * .84f) : SkinSampler(cell, cell, 1e9f);
    const auto corner = [&](int at, int material, SkinPoint& p) {
        uint32_t k;
        if (size_t(at) * 4 + 4 > i.size()) return false;
        std::memcpy(&k, i.data() + size_t(at) * 4, 4);
        if ((size_t(k) + 1) * kVertex > v.size()) return false;
        const char* from = v.data() + size_t(k) * kVertex;
        std::memcpy(&p.p, from, 12);
        std::memcpy(&p.n, from + 12, 12);
        std::memcpy(&p.u, from + 24, 4);
        std::memcpy(&p.v, from + 28, 4);
        std::memcpy(p.bone, from + 32, 4);
        std::memcpy(p.weight, from + 36, 16);
        p.material = material;
        return true;
    };
    for (const auto& s : m.sections)
        for (int k = s.start; k + 2 < s.start + s.total; k += 3) {
            SkinPoint a, b, c;
            if (corner(k, s.material, a) && corner(k + 1, s.material, b) && corner(k + 2, s.material, c)) sampler.add(a, b, c);
        }
    return sampler.take();
}
