/*
 * This file is part of PokéFinder
 * Copyright (C) 2017-2024 by Admiral_Fish, bumba, and EzPzStreamz
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 3
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "Jump.hpp"
#include <Core/RNG/SIMD.hpp>
#include <algorithm>
#include <bit>

template <typename PolyType>
static void setBit(PolyType &p, u32 pos)
{
    p[pos / 64] |= (1ULL << (pos % 64));
}

template <typename PolyType>
static bool getBit(const PolyType &p, u32 pos)
{
    return (p[pos / 64] >> (pos % 64)) & 1;
}

template <int period>
void xorShifted(PolyArray<period * 2> &dst, const PolyArray<period> &src, size_t bitShift)
{
    size_t wordShift = bitShift / 64;
    size_t subShift = bitShift % 64;

    if (subShift == 0)
    {
        for (size_t i = 0; i < src.size(); i++)
        {
            dst[i + wordShift] ^= src[i];
        }
    }
    else
    {
        size_t invShift = 64 - subShift;
        u64 carry = 0;
        for (size_t i = 0; i < src.size(); i++)
        {
            u64 w = src[i];
            dst[i + wordShift] ^= (w << subShift) | carry;
            carry = w >> invShift;
        }
        if (src.size() + wordShift < dst.size())
        {
            dst[src.size() + wordShift] ^= carry;
        }
    }
}

/**
 * @brief Squares polynomial followed with reduction by the \p characteristic
 *
 * @tparam period RNG period size in bits
 * @param a Input polynomial
 * @param characteristic Polynomial that describes linear transformation
 */
template <int period>
static PolyArray<period> polySquareMod(const PolyArray<period> &a, const PolyArray<period> &characteristic)
{
    // prod = a * a
    PolyArray<period * 2> prod { };
    for (size_t i = 0; i < a.size(); i++)
    {
        if (a[i] != 0)
        {
            v32x4_store(reinterpret_cast<u32 *>(&prod[2 * i]), v128_clmul64(a[i], a[i]));
        }
    }

    // Reduce prod by characteristic
    for (size_t bit = prod.size() * 64 - 1; bit >= period; bit--)
    {
        if (getBit(prod, bit))
        {
            prod[bit / 64] &= ~(1ULL << (bit % 64));
            xorShifted<period>(prod, characteristic, bit - period);
        }
    }

    PolyArray<period> res;
    std::copy_n(prod.begin(), res.size(), res.begin());

    return res;
}

/**
 * @brief Multiples polynomial by 2 followed with reduction by the \p characteristic
 *
 * @tparam period RNG period size in bits
 * @param a Polynomial
 * @param characteristic Polynomial that describes linear transformation
 */
template <int period>
static void polyMultMod(PolyArray<period> &a, const PolyArray<period> &characteristic) noexcept
{
    u64 carry = 0;
    for (size_t i = 0; i < a.size(); i++)
    {
        u64 nextCarry = a[i] >> 63;
        a[i] = (a[i] << 1) | carry;
        carry = nextCarry;
    }

    constexpr size_t topWord = (period - 1) / 64;

    // Check if the x^period bit overflowed
    bool overflow;
    if constexpr (period % 64 == 0)
    {
        overflow = (carry != 0);
    }
    else
    {
        constexpr u64 overflowMask = 1ULL << (period % 64);
        overflow = (a[topWord] & overflowMask) != 0;
    }

    if (overflow)
    {
        if constexpr (period % 64 != 0)
        {
            constexpr u64 keepMask = (1ULL << (period % 64)) - 1;
            a[topWord] &= keepMask;
        }
        for (size_t i = 0; i < a.size(); i++)
        {
            a[i] ^= characteristic[i];
        }
    }
}

namespace Jump
{
    template <int period>
    PolyArray<period> computeJumpPolynomial(u32 advances, const PolyArray<period> &characteristic)
    {
        // We can ignore all leading zeros
        // We can also skip the first 1bit as it will only compute jump to 2
        int start = 31 - std::countl_zero(advances);

        PolyArray<period> jump { };
        setBit(jump, 1);

        for (int k = start - 1; k >= 0; k--)
        {
            jump = polySquareMod<period>(jump, characteristic);
            if ((advances >> k) & 1)
            {
                polyMultMod<period>(jump, characteristic);
            }
        }
        return jump;
    }

    template PolyArray<127> computeJumpPolynomial<127>(u32, const PolyArray<127> &);
    template PolyArray<128> computeJumpPolynomial<128>(u32, const PolyArray<128> &);
    template PolyArray<19937> computeJumpPolynomial<19937>(u32, const PolyArray<19937> &);
    template PolyArray<19968> computeJumpPolynomial<19968>(u32, const PolyArray<19968> &);
}
