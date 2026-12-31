//=================================================================================
// Libraries To Include
//=================================================================================
#include "GenerateSkyIsland.h"
#include "Async/Async.h"
//=================================================================================

//=================================================================================
// Namespace: IslandNoise
//=================================================================================
namespace IslandNoise {
	//=============================================================================
	///*** Deterministic Math Helpers ***///
	//=============================================================================
	FORCEINLINE float Smooth(float A, float B, float X) {
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
		//=========================================================================
	} //

	float Hash(int32 X, int32 Y, int32 Seed) {
		uint32 H = (static_cast<uint32>(X) * 374761393u)
			^ (static_cast<uint32>(Y) * 668265263u)
			^ (static_cast<uint32>(Seed) * 1274126177u);
		H = (H ^ (H >> 13)) * 1103515245u;
		H ^= (H >> 16);
		return static_cast<float>(H) / static_cast<float>(0xFFFFFFFFu);
		//=========================================================================
	} //

	float Noise2D(float X, float Y, int32 Seed) {
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float U = Smooth(0.f, 1.f, X - IX);
		const float V = Smooth(0.f, 1.f, Y - IY);
		return FMath::Lerp(
			FMath::Lerp(Hash(IX, IY, Seed), Hash(IX + 1, IY, Seed), U),
			FMath::Lerp(Hash(IX, IY + 1, Seed), Hash(IX + 1, IY + 1, Seed), U), V);
		//=========================================================================
	} //

	float FBM(float X, float Y, int32 Seed) {
		return (Noise2D(X, Y, Seed) * 4.f
			+ Noise2D(X * 2.f + 17.f, Y * 2.f + 17.f, Seed) * 2.f
			+ Noise2D(X * 4.f + 41.f, Y * 4.f + 41.f, Seed)) / 7.f;
		//=========================================================================
	} //

	float Noise3D(float X, float Y, float Z, int32 Seed) {
		const int32 IZ = FMath::FloorToInt(Z);
		const float W = Smooth(0.f, 1.f, Z - IZ);
		return FMath::Lerp(
			Noise2D(X + IZ * 37.f, Y + IZ * 59.f, Seed),
			Noise2D(X + (IZ + 1) * 37.f, Y + (IZ + 1) * 59.f, Seed), W);
		//=========================================================================
	} //

	float Ridge(float X, float Y, int32 Seed) {
		return 1.f - FMath::Abs(2.f * FBM(X, Y, Seed) - 1.f);
		//=========================================================================
	} //

	float Profile(float T, float Rough = 1.f) {
		return 0.22f * (1.f - FMath::Pow(T, 10.f)) + 0.78f * FMath::Pow(1.f - T, 1.5f) * Rough;
		//=========================================================================
	} //
	//=============================================================================
} // namespace IslandNoise
//=================================================================================

//=================================================================================
// Function, Constructor
//---------------------------------------------------------------------------------
ASkyIslandRuntimeActor::ASkyIslandRuntimeActor() {
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	IslandMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("IslandMesh"));
	IslandMesh->SetupAttachment(Root);
	IslandMesh->bUseAsyncCooking = true;

	WaterfallMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("WaterfallMesh"));
	WaterfallMesh->SetupAttachment(Root);
	WaterfallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	//=============================================================================
} //
//=================================================================================
// Function, BeginPlay
//---------------------------------------------------------------------------------
void ASkyIslandRuntimeActor::BeginPlay() {
	Super::BeginPlay();
	Config.SpawnLocation = GetActorLocation();
	GenerateAsync();
	//=============================================================================
} //
//=================================================================================
// Function, Generate Sky Island (Blueprint Entrypoint)
//---------------------------------------------------------------------------------
void ASkyIslandRuntimeActor::GenerateSkyIsland(int32 Seed, bool bWater, FSkyIslandVec3 Location, float Scale) {
	Config.Seed = Seed;
	Config.bHasWater = bWater;
	Config.SpawnLocation = Location.ToFVector();
	Config.IslandScale = FMath::Max(0.01f, Scale);
	GenerateAsync();
	//=============================================================================
} //
//=================================================================================
// Function, Generate Async
//---------------------------------------------------------------------------------
void ASkyIslandRuntimeActor::GenerateAsync() {
	const FSkyIslandConfig Cfg = Config;
	const uint64 Token = ++GenerationToken;
	TWeakObjectPtr<ASkyIslandRuntimeActor> WeakThis(this);

	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [WeakThis, Cfg, Token]() {
		if (!WeakThis.IsValid()) { return; }

		TArray<FVector> Verts;
		TArray<int32> TopTris, RockTris;
		TArray<FCavernRoomData> Rooms;
		TArray<FRiverTrackData> Rivers;
		FRibbonMeshBuffer Waterfall;

		WeakThis->BuildIslandData(Cfg, Verts, TopTris, RockTris, Rooms, Rivers, Waterfall);

		AsyncTask(ENamedThreads::GameThread, [WeakThis, Token, TargetLoc = Cfg.SpawnLocation, Scale = Cfg.IslandScale,
			Verts = MoveTemp(Verts),
			TopTris = MoveTemp(TopTris),
			RockTris = MoveTemp(RockTris),
			Rivers = MoveTemp(Rivers),
			Waterfall = MoveTemp(Waterfall)]() mutable {
				if (!WeakThis.IsValid()) { return; }
				WeakThis->ApplyGeneratedData(
					Token, TargetLoc, Scale, MoveTemp(Verts), MoveTemp(TopTris), MoveTemp(RockTris),
					MoveTemp(Rivers), MoveTemp(Waterfall));
				//=====================================================================
			});
		//=========================================================================
		});
	//=============================================================================
} //
//=================================================================================
// Function, Build Island Data
//---------------------------------------------------------------------------------
void ASkyIslandRuntimeActor::BuildIslandData(
	const FSkyIslandConfig& Cfg,
	TArray<FVector>& OutVerts,
	TArray<int32>& OutTopTris,
	TArray<int32>& OutRockTris,
	TArray<FCavernRoomData>& OutRooms,
	TArray<FRiverTrackData>& OutRivers,
	FRibbonMeshBuffer& OutWaterfall) const {
	using namespace IslandNoise;

	const int32 Segs = FMath::Max(8, Cfg.Segments);
	const int32 Rings = FMath::Max(4, Cfg.Rings);

	//-----------------------------------------------------------------------------
	// Shell Profile Lambdas
	//-----------------------------------------------------------------------------
	auto Rim = [&](float A) {
		const float N = FBM(FMath::Cos(A) * 1.6f + 50.f, FMath::Sin(A) * 1.6f + 50.f, Cfg.Seed);
		return Cfg.RadiusCm * (1.f + Cfg.Coast * (2.f * N - 1.f));
		};

	auto TopZ = [&](float X, float Y, float T) {
		const float N = FBM(X / Cfg.RadiusCm * 2.f + 90.f, Y / Cfg.RadiusCm * 2.f + 90.f, Cfg.Seed);
		return Cfg.TopHeightCm * N * (1.f - Smooth(0.7f, 1.f, T));
		};

	auto Slope = [&](float A, float S) -> FVector {
		const float Z = -Cfg.DepthCm * S;
		const float Width = FMath::Pow(1.f - S, Cfg.Taper) * (1.f - 0.25f * Smooth(0.12f, 0.5f, S) * (1.f - S));
		const float RBase = FMath::Lerp(Rim(A), Cfg.RadiusCm, Smooth(0.1f, 0.9f, S)) * Width;
		const float NX = RBase * FMath::Cos(A) / Cfg.RadiusCm;
		const float NY = RBase * FMath::Sin(A) / Cfg.RadiusCm;
		const float NZ = Z / Cfg.RadiusCm;
		const float Big = 1.f - FMath::Abs(2.f * Noise3D(NX * 2.6f + 130.f, NY * 2.6f + 130.f, NZ * 0.9f + 9.f, Cfg.Seed) - 1.f);
		const float Small = Noise3D(NX * 6.f + 210.f, NY * 6.f + 210.f, NZ * 3.5f + 20.f, Cfg.Seed);
		const float Rough = Cfg.Crags * (Big - 0.6f) + Cfg.Lumps * (Small - 0.5f);
		const float R = RBase * (1.f + Rough * Smooth(0.f, 0.15f, S));
		return FVector(R * FMath::Cos(A), R * FMath::Sin(A), Z);
		};

	auto Underside = [&](float A, float T) -> FVector {
		const float R = T * Rim(A);
		const float X = R * FMath::Cos(A), Y = R * FMath::Sin(A);
		const float Rid = Ridge(X / Cfg.RadiusCm * 3.f + 130.f, Y / Cfg.RadiusCm * 3.f + 130.f, Cfg.Seed);
		const float D = Profile(T, FMath::Lerp(1.f, 0.35f + 1.1f * Rid * Rid, Cfg.Spikes)) * Cfg.Layers;
		const float Fl = FMath::FloorToFloat(D);
		const float Stepped = Fl + Smooth(0.25f, 0.75f, D - Fl);
		return FVector(X, Y, -Cfg.DepthCm * FMath::Lerp(D, Stepped, Cfg.Strata) / Cfg.Layers);
		};

	//-----------------------------------------------------------------------------
	// Generate Vertices & Triangles
	//-----------------------------------------------------------------------------
	OutVerts.Reset();
	OutTopTris.Reset();
	OutRockTris.Reset();
	OutVerts.Add(FVector(0.f, 0.f, TopZ(0.f, 0.f, 0.f)));

	for (int32 i = 1; i <= Rings; ++i) {
		const float T = FMath::Sin(static_cast<float>(i) / Rings * HALF_PI);
		for (int32 k = 0; k < Segs; ++k) {
			const float A = static_cast<float>(k) / Segs * TWO_PI;
			const float R = T * Rim(A);
			const float X = R * FMath::Cos(A), Y = R * FMath::Sin(A);
			OutVerts.Add(FVector(X, Y, (i == Rings) ? 0.f : TopZ(X, Y, T)));
		}
	}

	for (int32 i = 1; i < Rings; ++i) {
		const float T = FMath::Sin(static_cast<float>(Rings - i) / Rings * HALF_PI);
		const float S = Profile(T);
		const float W = Smooth(Cfg.BlendStart, Cfg.BlendEnd, S);
		for (int32 k = 0; k < Segs; ++k) {
			const float A = static_cast<float>(k) / Segs * TWO_PI;
			const FVector PSlope = Slope(A, S), PUnder = Underside(A, T);
			OutVerts.Add(W <= 0.f ? PSlope : (W >= 1.f ? PUnder : FMath::Lerp(PSlope, PUnder, W)));
		}
	}
	OutVerts.Add(Underside(0.f, 0.f));

	const int32 RingCount = Rings * 2 - 1;
	const int32 LastIdx = OutVerts.Num() - 1;
	auto Vid = [&](int32 R, int32 S) { return 1 + R * Segs + (S % Segs); };

	for (int32 s = 0; s < Segs; ++s) {
		OutTopTris.Append({ 0, Vid(0, s + 1), Vid(0, s) });
		for (int32 r = 0; r < RingCount - 1; ++r) {
			const int32 A = Vid(r, s), B = Vid(r, s + 1), C = Vid(r + 1, s), D = Vid(r + 1, s + 1);
			auto& Target = (r < Rings - 1) ? OutTopTris : OutRockTris;
			Target.Append({ A, B, C, B, D, C });
		}
		OutRockTris.Append({ LastIdx, Vid(RingCount - 1, s), Vid(RingCount - 1, s + 1) });
	}

	//-----------------------------------------------------------------------------
	// Cavern Metadata (No Runtime Boolean Stall)
	//-----------------------------------------------------------------------------
	FRandomStream Rng(Cfg.Seed * 7919 + 13);
	OutRooms.Reset();
	for (int32 i = 0; i < Cfg.CavernCount; ++i) {
		const float Rad = Cfg.CavernSizeCm * Rng.FRandRange(0.75f, 1.2f);
		const float H = FMath::Min(Rad * 0.95f, 1.2f * Cfg.TunnelWidthCm) * Rng.FRandRange(0.95f, 1.2f);
		const float Z = (i == 0) ? -(H + Rng.FRandRange(180.f, 300.f)) : (OutRooms.Last().Center.Z - Rng.FRandRange(100.f, 350.f));
		const float Reach = Cfg.RadiusCm * 0.5f * FMath::Sqrt(Rng.FRand());
		const float Ang = Rng.FRandRange(0.f, TWO_PI);
		OutRooms.Add({ FVector(Reach * FMath::Cos(Ang), Reach * FMath::Sin(Ang), Z), Rad, H });
	}

	//-----------------------------------------------------------------------------
	// Spline Rivers & Waterfall Ribbons (20-30 cm Wading Clamp)
	//-----------------------------------------------------------------------------
	OutRivers.Reset();
	OutWaterfall = FRibbonMeshBuffer{};
	if (!Cfg.bHasWater || Cfg.RiverCount <= 0) { return; }

	const float ClampedBaseDepth = FMath::Clamp(Cfg.MaxWadingDepthCm, 20.f, 30.f);
	const float ClampedMinDepth = FMath::Clamp(Cfg.MinWadingDepthCm, 20.f, ClampedBaseDepth);

	for (int32 r = 0; r < Cfg.RiverCount; ++r) {
		const float Ang = (static_cast<float>(r) / Cfg.RiverCount) * TWO_PI + Rng.FRandRange(-0.4f, 0.4f);
		const FVector OutDir(FMath::Cos(Ang), FMath::Sin(Ang), 0.f);
		const float RimR = Rim(Ang) * 0.96f;
		const FVector Start(OutDir.X * Cfg.RadiusCm * 0.25f, OutDir.Y * Cfg.RadiusCm * 0.25f, 10.f);
		const FVector End(OutDir.X * RimR, OutDir.Y * RimR, 0.f);

		FRiverTrackData Track;
		Track.OutDir = OutDir;
		Track.LipPoint = End;

		const int32 Steps = 16;
		for (int32 k = 0; k <= Steps; ++k) {
			const float U = static_cast<float>(k) / Steps;
			FVector P = FMath::Lerp(Start, End, U);
			const FVector Side(-OutDir.Y, OutDir.X, 0.f);
			P += Side * (FMath::Sin(U * PI * 2.f + r) * Cfg.RadiusCm * 0.08f);
			P.Z = TopZ(P.X, P.Y, U);

			const float LipTaper = 1.f - 0.45f * FMath::Max(0.f, U * 4.f - 3.f);
			const float Depth = FMath::Clamp(ClampedBaseDepth * LipTaper, 8.f, ClampedMinDepth);

			Track.Points.Add(P);
			Track.Widths.Add(Cfg.RiverWidthCm * (0.85f + 0.15f * Noise2D(U * 4.f, r * 11.f, Cfg.Seed)));
			Track.Depths.Add(Depth);
		}
		OutRivers.Add(MoveTemp(Track));

		const int32 AcrossSegs = 12;
		const int32 DropSegs = 24;
		const int32 BaseVert = OutWaterfall.Vertices.Num();
		const FVector Side(-OutDir.Y, OutDir.X, 0.f);
		const float HalfW = Cfg.RiverWidthCm * 0.5f;

		for (int32 d = 0; d <= DropSegs; ++d) {
			const float Q = static_cast<float>(d) / DropSegs;
			const float Drop = Cfg.WaterfallLengthCm * FMath::Pow(Q, 1.35f);
			const float OutThrow = 260.f * FMath::Sqrt(2.f * Drop / 981.f);
			const float Alpha = 1.f - Smooth(0.45f, 1.f, Q);

			for (int32 a = 0; a <= AcrossSegs; ++a) {
				const float C = (static_cast<float>(a) / AcrossSegs) * 2.f - 1.f;
				const float Spread = 1.f + 0.45f * Q;
				const FVector Pos = End + Side * (C * HalfW * Spread) + OutDir * OutThrow - FVector(0.f, 0.f, Drop);
				const float Foam = FMath::Clamp(0.75f + 0.25f * Q, 0.f, 1.f);

				OutWaterfall.Vertices.Add(Pos);
				OutWaterfall.UV0.Add(FVector2D(C * HalfW, Drop));
				OutWaterfall.Colors.Add(FLinearColor(Foam, Alpha, 0.f, 1.f));
			}
		}

		const int32 RowStride = AcrossSegs + 1;
		for (int32 d = 0; d < DropSegs; ++d) {
			for (int32 a = 0; a < AcrossSegs; ++a) {
				const int32 V0 = BaseVert + d * RowStride + a;
				const int32 V1 = V0 + 1;
				const int32 V2 = V0 + RowStride;
				const int32 V3 = V2 + 1;
				OutWaterfall.Triangles.Append({ V0, V2, V1, V1, V2, V3 });
			}
		}
	}
	//=============================================================================
} //
//=================================================================================
// Function, Apply Generated Data
//---------------------------------------------------------------------------------
void ASkyIslandRuntimeActor::ApplyGeneratedData(
	uint64 Token,
	FVector TargetLocation,
	float AppliedScale,
	TArray<FVector>&& Verts,
	TArray<int32>&& TopTris,
	TArray<int32>&& RockTris,
	TArray<FRiverTrackData>&& Rivers,
	FRibbonMeshBuffer&& Waterfall) {
	if (Token != GenerationToken) { return; }

	// Apply scale via a matrix against the island mesh and waterfall vertices so
	// root/spline transforms stay clean and wading-depth checks keep their ratio.
	const FMatrix ScaleMat = FScaleMatrix(AppliedScale);
	for (FVector& V : Verts) {
		V = ScaleMat.TransformPosition(V);
	}
	for (FVector& V : Waterfall.Vertices) {
		V = ScaleMat.TransformPosition(V);
	}

	SetActorLocation(TargetLocation);

	TArray<FVector> Normals;
	Normals.Init(FVector::UpVector, Verts.Num());
	TArray<FVector2D> UVs;
	UVs.SetNum(Verts.Num());
	for (int32 i = 0; i < Verts.Num(); ++i) {
		UVs[i] = FVector2D(Verts[i].X * 0.001f, Verts[i].Y * 0.001f);
	}
	TArray<FProcMeshTangent> Tangents;
	TArray<FColor> Colors;

	IslandMesh->ClearAllMeshSections();
	IslandMesh->CreateMeshSection(0, Verts, TopTris, Normals, UVs, Colors, Tangents, true);
	IslandMesh->CreateMeshSection(1, Verts, RockTris, Normals, UVs, Colors, Tangents, true);
	if (GrassMaterial) { IslandMesh->SetMaterial(0, GrassMaterial); }
	if (RockMaterial) { IslandMesh->SetMaterial(1, RockMaterial); }

	// Rebuild spline components (no riverbed carve)
	for (USplineComponent* Comp : RiverSplines) {
		if (Comp) { Comp->DestroyComponent(); }
	}
	RiverSplines.Reset();
	GeneratedRivers = MoveTemp(Rivers);

	for (int32 i = 0; i < GeneratedRivers.Num(); ++i) {
		USplineComponent* Spline = NewObject<USplineComponent>(this, *FString::Printf(TEXT("RiverSpline_%d"), i));
		Spline->RegisterComponent();
		Spline->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		Spline->ClearSplinePoints(false);

		for (const FVector& Pt : GeneratedRivers[i].Points) {
			Spline->AddSplinePoint(Pt * AppliedScale, ESplineCoordinateSpace::Local, false);
		}
		Spline->UpdateSpline();
		RiverSplines.Add(Spline);
	}

	// Waterfall ribbon
	WaterfallMesh->ClearAllMeshSections();
	if (Waterfall.Vertices.Num() > 0) {
		TArray<FVector> WNorms;
		WNorms.Init(FVector::ForwardVector, Waterfall.Vertices.Num());
		TArray<FProcMeshTangent> WTans;
		TArray<FColor> WCols;
		WCols.Reserve(Waterfall.Colors.Num());
		for (const FLinearColor& C : Waterfall.Colors) { WCols.Add(C.ToFColor(false)); }

		WaterfallMesh->CreateMeshSection(0, Waterfall.Vertices, Waterfall.Triangles, WNorms, Waterfall.UV0, WCols, WTans, false);
		if (WaterfallMaterial) { WaterfallMesh->SetMaterial(0, WaterfallMaterial); }
	}
	//=============================================================================
} //
//=================================================================================
// Function, Sample Wading Depth At Location
//---------------------------------------------------------------------------------
float ASkyIslandRuntimeActor::SampleWadingDepthAtLocation(const FVector& WorldLocation) const {
	const float InvScale = (Config.IslandScale > KINDA_SMALL_NUMBER) ? (1.f / Config.IslandScale) : 1.f;
	const FVector LocalPt = GetActorTransform().InverseTransformPosition(WorldLocation) * InvScale;
	for (int32 i = 0; i < GeneratedRivers.Num(); ++i) {
		const FRiverTrackData& Track = GeneratedRivers[i];
		for (int32 k = 0; k < Track.Points.Num(); ++k) {
			const float HalfW = Track.Widths.IsValidIndex(k) ? Track.Widths[k] * 0.5f : 120.f;
			const float DistXY = FVector2D::Distance(FVector2D(LocalPt.X, LocalPt.Y), FVector2D(Track.Points[k].X, Track.Points[k].Y));
			if (DistXY <= HalfW && FMath::Abs(LocalPt.Z - Track.Points[k].Z) <= 80.f) {
				const float Depth = Track.Depths.IsValidIndex(k) ? Track.Depths[k] : 25.f;
				return FMath::Clamp(Depth, 20.f, 30.f);
			}
		}
	}
	return 0.f;
	//=============================================================================
} //
//=================================================================================
// End of GenerateSkyIsland.cpp
//=================================================================================