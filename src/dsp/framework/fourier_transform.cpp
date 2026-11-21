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

#include "fourier_transform.h"

#include <complex>
#include <cstring>

#if INTEL_IPP
#include "ipps.h"
#elif defined(__APPLE__)
#define VIMAGE_H
#include <Accelerate/Accelerate.h>
#else
#include "kissfft/kissfft.h"
#endif

namespace modulith {

#if INTEL_IPP

  struct FourierTransform::Impl {
      explicit Impl(int bits) : size(1 << bits) {
        int spec_size = 0;
        int spec_buffer_size = 0;
        int buffer_size = 0;
        ippsFFTGetSize_R_32f(bits, IPP_FFT_DIV_INV_BY_N, ippAlgHintNone, &spec_size, &spec_buffer_size, &buffer_size);

        spec = std::make_unique<Ipp8u[]>(spec_size);
        spec_buffer = std::make_unique<Ipp8u[]>(spec_buffer_size);
        buffer = std::make_unique<Ipp8u[]>(buffer_size);

        ippsFFTInit_R_32f(&ipp_specs, bits, IPP_FFT_DIV_INV_BY_N, ippAlgHintNone, spec.get(), spec_buffer.get());
      }

      void forward(float* data) {
        data[size] = 0.0f;
        ippsFFTFwd_RToPerm_32f_I((Ipp32f*)data, ipp_specs, buffer.get());
        data[size] = data[1];
        data[size + 1] = 0.0f;
        data[1] = 0.0f;
      }

      void inverse(float* data) {
        data[1] = data[size];
        ippsFFTInv_PermToR_32f_I((Ipp32f*)data, ipp_specs, buffer.get());
        memset(data + size, 0, size * sizeof(float));
      }

      int size;
      IppsFFTSpec_R_32f* ipp_specs = nullptr;
      std::unique_ptr<Ipp8u[]> spec;
      std::unique_ptr<Ipp8u[]> spec_buffer;
      std::unique_ptr<Ipp8u[]> buffer;
  };

#elif defined(__APPLE__)

  // Same arithmetic as JUCE's AppleFFT (juce::dsp::FFT on Apple platforms), which this
  // replaced in S6; renders are bit-identical.
  struct FourierTransform::Impl {
      explicit Impl(int bits_in) :
          setup(vDSP_create_fftsetup(static_cast<vDSP_Length>(bits_in), 2)), bits(static_cast<vDSP_Length>(bits_in)),
          size(vDSP_Length(1) << bits_in) { }
      ~Impl() { vDSP_destroy_fftsetup(setup); }

      void forward(float* data) {
        static const float kMult = 0.5f;
        data[size] = 0.0f;
        DSPSplitComplex split = { data, data + 1 };
        vDSP_fft_zrip(setup, &split, 2, bits, kFFTDirection_Forward);
        vDSP_vsmul(data, 1, &kMult, data, 1, size);

        data[size] = data[1];
        data[size + 1] = 0.0f;
        data[1] = 0.0f;
      }

      void inverse(float* data) {
        float multiplier = 1.0f / size;
        DSPSplitComplex split = { data, data + 1 };
        data[1] = data[size];

        vDSP_fft_zrip(setup, &split, 2, bits, kFFTDirection_Inverse);
        vDSP_vsmul(data, 1, &multiplier, data, 1, size * 2);
        memset(data + size, 0, size * sizeof(float));
      }

      FFTSetup setup;
      vDSP_Length bits;
      vDSP_Length size;
  };

#else

  // kissfft is a full complex FFT; this adapts it to the packing the vDSP path produces and
  // expects (the reference behaviour, bit-identical to JUCE's AppleFFT):
  //   forward: bins 0..size/2 as interleaved (re, im) in data[0..size+1], with data[1] = 0
  //            (DC has no imaginary part) and the Nyquist bin's real part at data[size];
  //            data[size + 2..2 * size) is left zero.
  //   inverse: reads that layout; anything in the upper half is ignored.
  // (Upstream's kissfft branch, never used upstream, dropped the Nyquist bin and left the
  // negative frequencies in the upper half, so forward followed by inverse was not an
  // identity. Fixed in S6, found by the Linux run of modulith_dsp_tests.)
  struct FourierTransform::Impl {
      explicit Impl(int bits) :
          size(size_t(1) << bits), forward_fft(size, false), inverse_fft(size, true),
          buffer(std::make_unique<std::complex<float>[]>(size)) { }

      void forward(float* data) {
        for (int i = static_cast<int>(size) - 1; i >= 0; --i) {
          data[2 * i] = data[i];
          data[2 * i + 1] = 0.0f;
        }

        forward_fft.transform((std::complex<float>*)data, buffer.get());

        // Positive half only (DC .. Nyquist), as vDSP's packed real transform.
        memcpy(data, buffer.get(), (size + 2) * sizeof(float));
        data[1] = 0.0f;
        data[size + 1] = 0.0f;
        memset(data + size + 2, 0, (size - 2) * sizeof(float));
      }

      void inverse(float* data) {
        // A real signal's spectrum from its positive half: x = (2 / N) Re(IFFT(Y)) with
        // Y[0] = X[0] / 2, Y[N/2] = X[N/2] / 2, Y[k] = X[k] in between, and zero above.
        data[0] *= 0.5f;
        data[1] = 0.0f;
        data[size] *= 0.5f;
        data[size + 1] = 0.0f;
        memset(data + size + 2, 0, (size - 2) * sizeof(float));
        inverse_fft.transform((std::complex<float>*)data, buffer.get());

        float multiplier = 2.0f / size;
        for (size_t i = 0; i < size; ++i)
          data[i] = buffer[i].real() * multiplier;

        memset(data + size, 0, size * sizeof(float));
      }

      size_t size;
      kissfft<float> forward_fft;
      kissfft<float> inverse_fft;
      std::unique_ptr<std::complex<float>[]> buffer;
  };

#endif

  FourierTransform::FourierTransform(int bits) : impl_(std::make_unique<Impl>(bits)) { }
  FourierTransform::~FourierTransform() = default;

  void FourierTransform::transformRealForward(float* data) {
    impl_->forward(data);
  }
  void FourierTransform::transformRealInverse(float* data) {
    impl_->inverse(data);
  }

} // namespace modulith
