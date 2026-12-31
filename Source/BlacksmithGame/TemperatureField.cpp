// ============================================================================
// TemperatureField.cpp
// ============================================================================

// ============================================================================
// Libraries
// ============================================================================
#include "TemperatureField.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

// ============================================================================
// Noise Helpers
// ============================================================================
namespace TemperatureNoise {

	// Function, MixBits
	// ------------------------------------------------------------------------
	static uint32 MixBits(uint32 H) {
		H = (H ^ (H >> 15)) * 0x2c1b3c6du;
		H = (H ^ (H >> 12)) * 0x297a2d39u;
		return H ^ (H >> 15);
	}

	// Function, Hash3
	// ------------------------------------------------------------------------
	static uint32 Hash3(const int32& X, const int32& Y, const int32& Z, const int32& Seed) {
		uint32 H = static_cast<uint32>(Seed) ^ 0x9e3779b9u;
		H = MixBits(H ^ (static_cast<uint32>(X) * 0x27d4eb2du));
		H = MixBits(H ^ (static_cast<uint32>(Y) * 0x165667b1u));
		H = MixBits(H ^ (static_cast<uint32>(Z) * 0x9e3779b1u));
		return H;
	}

	// Function, Blend
	// ------------------------------------------------------------------------
	static double Blend(const double& A, const double& B, const double& T) {
		return A + (B - A) * T;
	}

	// Function, Fade
	// ------------------------------------------------------------------------
	static double Fade(const double& T) {
		return T * T * T * (T * (T * 6.0 - 15.0) + 10.0);
	}

	// Function, Gradient
	// ------------------------------------------------------------------------
	static double Gradient(const int32& Hash, const double& X, const double& Y, const double& Z) {
		int32 H = Hash & 15;
		double U = H < 8 ? X : Y;
		double V = H < 4 ? Y : ((H == 12 || H == 14) ? X : Z);
		return ((H & 1) == 0 ? U : -U) + ((H & 2) == 0 ? V : -V);
	}

	// Function, Perlin
	// ------------------------------------------------------------------------
	// Smooth noise, about -1 to 1
	static double Perlin(const TArray<int32>& P, const double& InX, const double& InY, const double& InZ) {
		double FloorX = FMath::FloorToDouble(InX);
		double FloorY = FMath::FloorToDouble(InY);
		double FloorZ = FMath::FloorToDouble(InZ);
		int32 IX = static_cast<int32>(FloorX) & 255;
		int32 IY = static_cast<int32>(FloorY) & 255;
		int32 IZ = static_cast<int32>(FloorZ) & 255;
		double X = InX - FloorX;
		double Y = InY - FloorY;
		double Z = InZ - FloorZ;
		double U = Fade(X);
		double V = Fade(Y);
		double W = Fade(Z);

		int32 A = P[IX] + IY;
		int32 B = P[IX + 1] + IY;
		int32 AA = P[A] + IZ;
		int32 AB = P[A + 1] + IZ;
		int32 BA = P[B] + IZ;
		int32 BB = P[B + 1] + IZ;

		double Low = Blend(
			Blend(Gradient(P[AA], X, Y, Z), Gradient(P[BA], X - 1.0, Y, Z), U),
			Blend(Gradient(P[AB], X, Y - 1.0, Z), Gradient(P[BB], X - 1.0, Y - 1.0, Z), U), V);
		double High = Blend(
			Blend(Gradient(P[AA + 1], X, Y, Z - 1.0), Gradient(P[BA + 1], X - 1.0, Y, Z - 1.0), U),
			Blend(Gradient(P[AB + 1], X, Y - 1.0, Z - 1.0), Gradient(P[BB + 1], X - 1.0, Y - 1.0, Z - 1.0), U), V);
		return Blend(Low, High, W);
	}
}

// ============================================================================
// Class Implementation, UTemperatureField
// ============================================================================

// Function Static, NewTemperatureField
// ----------------------------------------------------------------------------
UTemperatureField* UTemperatureField::NewTemperatureField(UObject* Owner, const int32& Seed) {
	if (!IsValid(Owner)) {
		return nullptr;
	}
	UTemperatureField* Field = NewObject<UTemperatureField>(Owner);
	Field->WorldSeed = Seed;

	// Shuffle 0-255 with the seed, then store it twice so lookups never wrap
	Field->Perm.SetNum(512);
	for (int32 i = 0; i < 256; i++) {
		Field->Perm[i] = i;
	}
	for (int32 i = 255; i > 0; i--) {
		int32 j = static_cast<int32>(TemperatureNoise::Hash3(i, Seed, 0x5eed, Seed) % static_cast<uint32>(i + 1));
		int32 Held = Field->Perm[i];
		Field->Perm[i] = Field->Perm[j];
		Field->Perm[j] = Held;
	}
	for (int32 i = 0; i < 256; i++) {
		Field->Perm[i + 256] = Field->Perm[i];
	}
	return Field;
}

// Function, GetTempAtCube
// ----------------------------------------------------------------------------
float UTemperatureField::GetTempAtCube(const FIntVector& Cube) const {
	if (Perm.Num() != 512) {
		return 0.f;		// not made with NewTemperatureField
	}

	// The JavaScript world is Y up, so height goes in the middle
	double X = static_cast<double>(Cube.X) / Lattice;
	double Y = static_cast<double>(Cube.Z) / Lattice;
	double Z = static_cast<double>(Cube.Y) / Lattice;

	double Noise = 0.0;
	double Strength = 1.0;
	double Total = 0.0;
	for (int32 i = 0; i < Octaves; i++) {
		Noise += Strength * TemperatureNoise::Perlin(Perm, X, Y, Z);
		Total += Strength;
		Strength *= 0.5;
		X *= 2.0;
		Y *= 2.0;
		Z *= 2.0;
	}
	Noise = Noise / Total * 1.15;	// Perlin stops short of 1, so stretch it

	double Alpha = Noise * 0.5 + 0.5;
	if (Alpha >= 1.0) { Alpha = 1.0; }
	if (Alpha <= 0.02) { Alpha = 0.02; }
	return static_cast<float>(TempMin + (TempMax - TempMin) * FMath::Pow(Alpha, static_cast<double>(HeatBias)));
}

// Function, GetCubeAt
// ----------------------------------------------------------------------------
FIntVector UTemperatureField::GetCubeAt(const FVector& Location) const {
	return FIntVector(
		static_cast<int32>(FMath::FloorToDouble(Location.X / CubeSize)),
		static_cast<int32>(FMath::FloorToDouble(Location.Y / CubeSize)),
		static_cast<int32>(FMath::FloorToDouble(Location.Z / CubeSize)));
}

// Function, GetCubeBounds
// ----------------------------------------------------------------------------
FBox UTemperatureField::GetCubeBounds(const FIntVector& Cube) const {
	FVector Min(Cube.X * CubeSize, Cube.Y * CubeSize, Cube.Z * CubeSize);
	return FBox(Min, Min + FVector(CubeSize, CubeSize, CubeSize));
}

// Function, GetTempColor
// ----------------------------------------------------------------------------
FColor UTemperatureField::GetTempColor(const float& Temp) const {
	static float Stops[5] = { 0.f, 0.35f, 0.62f, 0.84f, 1.f };
	static float Colors[5][3] = {
		{  79.f, 198.f, 255.f },	// ice blue
		{ 138.f, 216.f, 255.f },	// pale ice
		{ 255.f, 179.f,  71.f },	// warm
		{ 255.f, 106.f,  42.f },	// hot
		{ 255.f,  46.f,  24.f }		// burning red
	};
	float Alpha = (Temp - TempMin) / (TempMax - TempMin);
	if (Alpha >= 1.f) { Alpha = 1.f; }
	if (Alpha <= 0.f) { Alpha = 0.f; }

	int32 i = 1;
	while (i < 4 && Alpha > Stops[i]) {
		i++;
	}
	float T = (Alpha - Stops[i - 1]) / (Stops[i] - Stops[i - 1]);
	return FColor(
		static_cast<uint8>(Colors[i - 1][0] + (Colors[i][0] - Colors[i - 1][0]) * T),
		static_cast<uint8>(Colors[i - 1][1] + (Colors[i][1] - Colors[i - 1][1]) * T),
		static_cast<uint8>(Colors[i - 1][2] + (Colors[i][2] - Colors[i - 1][2]) * T));
}

// Function, UpdateGrid
// ----------------------------------------------------------------------------
bool UTemperatureField::UpdateGrid(const FVector& Location, const bool& bDrawEdges, const int32& Range) {
	FIntVector Cube = GetCubeAt(Location);
	int32 Reach = Range;
	if (Reach <= 0) { Reach = 0; }
	if (Reach >= 10) { Reach = 10; }	// 10 is already about 28,000 lines

	if (bHasUpdated && Cube == DrawnCube && bDrawEdges == bEdgesDrawn && (!bDrawEdges || Reach == DrawnRange)) {
		return false;
	}

	UWorld* World = GetWorld();
	if (!World) {
		return false;
	}
	if (bEdgesDrawn) {
		FlushPersistentDebugLines(World);
	}
	bHasUpdated = true;
	bEdgesDrawn = bDrawEdges;
	DrawnCube = Cube;
	DrawnRange = Reach;
	if (!bDrawEdges) {
		return true;
	}

	// Three edges per cube: its neighbors draw the rest
	for (int32 X = -Reach; X <= Reach; X++) {
		for (int32 Y = -Reach; Y <= Reach; Y++) {
			for (int32 Z = -Reach; Z <= Reach; Z++) {
				FIntVector Spot = Cube + FIntVector(X, Y, Z);
				FColor Color = GetTempColor(GetTempAtCube(Spot));
				FVector Corner = GetCubeBounds(Spot).Min;
				DrawDebugLine(World, Corner, Corner + FVector(CubeSize, 0.0, 0.0), Color, true);
				DrawDebugLine(World, Corner, Corner + FVector(0.0, CubeSize, 0.0), Color, true);
				DrawDebugLine(World, Corner, Corner + FVector(0.0, 0.0, CubeSize), Color, true);
			}
		}
	}
	return true;
}

// Function Override, GetWorld
// ----------------------------------------------------------------------------
UWorld* UTemperatureField::GetWorld() const {
	if (HasAnyFlags(RF_ClassDefaultObject) || !GetOuter()) {
		return nullptr;
	}
	return GetOuter()->GetWorld();
}

// ============================================================================
// End of File
// ============================================================================
