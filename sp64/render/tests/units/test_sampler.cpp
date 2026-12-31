// test_sampler.cpp - the unit draw's one sampler (unitSamplerDesc): the stock state for ModelAnisotropy 0/1 and
// anisotropic filtering for 2..16. No device is needed.
#include "c5r/units/draw.h"
#include "testkit.h"
#include <cfloat>

C5R_TEST(sampler_desc) {
    const D3D11_SAMPLER_DESC stock = c5r::units::unitSamplerDesc(0);
    CHECK_EQ(stock.Filter, D3D11_FILTER_MIN_MAG_MIP_LINEAR);
    CHECK_EQ(stock.MaxAnisotropy, 1u);
    CHECK_EQ(stock.AddressU, D3D11_TEXTURE_ADDRESS_WRAP);
    CHECK_EQ(stock.AddressV, D3D11_TEXTURE_ADDRESS_WRAP);
    CHECK_EQ(stock.AddressW, D3D11_TEXTURE_ADDRESS_WRAP);
    CHECK_EQ(stock.ComparisonFunc, D3D11_COMPARISON_NEVER);
    CHECK_EQ(stock.MinLOD, 0.0f);
    CHECK_EQ(stock.MaxLOD, FLT_MAX);
    const D3D11_SAMPLER_DESC one = c5r::units::unitSamplerDesc(1);
    CHECK_EQ(one.Filter, D3D11_FILTER_MIN_MAG_MIP_LINEAR);
    CHECK_EQ(one.MaxAnisotropy, 1u);
    const D3D11_SAMPLER_DESC af8 = c5r::units::unitSamplerDesc(8);
    CHECK_EQ(af8.Filter, D3D11_FILTER_ANISOTROPIC);
    CHECK_EQ(af8.MaxAnisotropy, 8u);
    CHECK_EQ(af8.AddressU, D3D11_TEXTURE_ADDRESS_WRAP);
    CHECK_EQ(af8.ComparisonFunc, D3D11_COMPARISON_NEVER);
    CHECK_EQ(af8.MinLOD, 0.0f);
    CHECK_EQ(af8.MaxLOD, FLT_MAX);
    CHECK_EQ(c5r::units::unitSamplerDesc(16).MaxAnisotropy, 16u);
    CHECK_EQ(c5r::units::unitSamplerDesc(99).MaxAnisotropy, 16u);
    CHECK_EQ(c5r::units::unitSamplerDesc(99).Filter, D3D11_FILTER_ANISOTROPIC);
}

C5R_TEST_MAIN
