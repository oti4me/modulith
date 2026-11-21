/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstddef>
#include <memory>

namespace modulith {

  // Real-input FFT with the packing the wavetable code expects: forward transforms put the
  // Nyquist bin at data[size] and zero data[1]; inverse transforms read it back and clear
  // the upper half. `data` holds 2 * size floats.
  //
  // Backends (fourier_transform.cpp): Intel IPP when INTEL_IPP is set, Accelerate (vDSP) on
  // Apple platforms, kissfft elsewhere. The implementation is out of line on purpose: with
  // fast-math, inlining the transform into the spectral-morph loops lets the compiler
  // re-associate the surrounding float math, which changes rendered audio.
  class FourierTransform {
    public:
      explicit FourierTransform(int bits);
      ~FourierTransform();

      FourierTransform(const FourierTransform&) = delete;
      FourierTransform& operator=(const FourierTransform&) = delete;

      void transformRealForward(float* data);
      void transformRealInverse(float* data);

    private:
      struct Impl;
      std::unique_ptr<Impl> impl_;
  };

  template <size_t bits>
  class FFT {
    public:
      static FourierTransform* transform() {
        static FFT<bits> instance;
        return &instance.fourier_transform_;
      }

    private:
      FFT() : fourier_transform_(bits) { }

      FourierTransform fourier_transform_;
  };

} // namespace modulith
