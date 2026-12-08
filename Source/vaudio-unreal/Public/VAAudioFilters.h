// AI-created

#pragma once

#include "CoreMinimal.h"

#include <cmath>

// A one-pole low pass per channel (y += (1 - a) * (x - y)). Its coefficient ramps to the target over each block, as stepping it straight there would click
struct FVAOnePoleLowPass
{
	void SetTarget(float InCoefficient)
	{
		Target = InCoefficient;
	}

	// Filters an interleaved block in place
	void Process(float* Samples, int32 NumFrames, int32 NumChannels)
	{
		if (State.Num() != NumChannels)
			State.Init(0.0f, NumChannels);

		const float start = Coefficient;
		const float step = (Target - start) / FMath::Max(NumFrames, 1);
		Coefficient = Target;

		for (int32 frame = 0; frame < NumFrames; ++frame)
		{
			const float coefficient = start + step * (frame + 1);

			for (int32 channel = 0; channel < NumChannels; ++channel)
			{
				float& sample = Samples[frame * NumChannels + channel];
				State[channel] += (1.0f - coefficient) * (sample - State[channel]);
				sample = State[channel];
			}
		}
	}

private:
	float Coefficient = 0.0f;
	float Target = 0.0f;

	// The last output, per channel
	TArray<float> State;
};

// An RBJ low shelf (slope 1) per channel, whose gain below Frequency is GainDb. Its coefficients ramp to the target over each block, like FVAOnePoleLowPass
struct FVALowShelf
{
	void SetTarget(float Frequency, float GainDb, float SampleRate)
	{
		const double a = std::pow(10.0, GainDb / 40.0);
		const double w = 2.0 * PI * FMath::Clamp((double)Frequency, 1.0, SampleRate * 0.49) / SampleRate;
		const double cosW = std::cos(w);

		// 2 sqrt(A) alpha, where alpha = sin(w) / 2 * sqrt(2) at a slope of 1
		const double twoSqrtAAlpha = std::sqrt(a) * std::sin(w) * std::sqrt(2.0);
		const double a0 = (a + 1.0) + (a - 1.0) * cosW + twoSqrtAAlpha;

		Target.B0 = a * ((a + 1.0) - (a - 1.0) * cosW + twoSqrtAAlpha) / a0;
		Target.B1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW) / a0;
		Target.B2 = a * ((a + 1.0) - (a - 1.0) * cosW - twoSqrtAAlpha) / a0;
		Target.A1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW) / a0;
		Target.A2 = ((a + 1.0) + (a - 1.0) * cosW - twoSqrtAAlpha) / a0;
	}

	// Filters an interleaved block in place
	void Process(float* Samples, int32 NumFrames, int32 NumChannels)
	{
		if (State.Num() != NumChannels)
			State.Init(FChannelState(), NumChannels);

		const FCoefficients start = Current;
		Current = Target;

		for (int32 frame = 0; frame < NumFrames; ++frame)
		{
			const FCoefficients c = FCoefficients::Lerp(start, Target, (frame + 1) / (double)FMath::Max(NumFrames, 1));

			for (int32 channel = 0; channel < NumChannels; ++channel)
			{
				float& sample = Samples[frame * NumChannels + channel];
				FChannelState& s = State[channel];
				const double y = c.B0 * sample + c.B1 * s.X1 + c.B2 * s.X2 - c.A1 * s.Y1 - c.A2 * s.Y2;
				s.X2 = s.X1;
				s.X1 = sample;
				s.Y2 = s.Y1;
				s.Y1 = y;
				sample = (float)y;
			}
		}
	}

private:
	// Normalised by a0. The defaults pass everything through
	struct FCoefficients
	{
		double B0 = 1.0, B1 = 0.0, B2 = 0.0, A1 = 0.0, A2 = 0.0;

		static FCoefficients Lerp(const FCoefficients& From, const FCoefficients& To, double T)
		{
			FCoefficients c;
			c.B0 = FMath::Lerp(From.B0, To.B0, T);
			c.B1 = FMath::Lerp(From.B1, To.B1, T);
			c.B2 = FMath::Lerp(From.B2, To.B2, T);
			c.A1 = FMath::Lerp(From.A1, To.A1, T);
			c.A2 = FMath::Lerp(From.A2, To.A2, T);
			return c;
		}
	};

	struct FChannelState
	{
		double X1 = 0.0, X2 = 0.0, Y1 = 0.0, Y2 = 0.0;
	};

	FCoefficients Current;
	FCoefficients Target;
	TArray<FChannelState> State;
};
