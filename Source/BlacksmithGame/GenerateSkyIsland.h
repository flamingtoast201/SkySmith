//=================================================================================
// Libraries To Include
//=================================================================================
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SplineComponent.h"
#include "ProceduralMeshComponent.h"
#include "GenerateSkyIsland.generated.h"
//=================================================================================

//=================================================================================
// Structs & Buffers
//=================================================================================
// Struct, Sky Island Vec3 (Blueprint-safe wrapper around X/Y/Z)
//---------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct BLACKSMITHGAME_API FSkyIslandVec3 {
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland")
	float X = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland")
	float Y = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland")
	float Z = 0.f;

	FVector ToFVector() const { return FVector(X, Y, Z); }
	static FSkyIslandVec3 FromFVector(const FVector& V) {
		return { static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z) };
	}
	//=============================================================================
}; //
//=================================================================================
// Struct, Sky Island Config
//---------------------------------------------------------------------------------
// Runtime generation settings (sizes in cm; wading depth clamped to 20-30 cm)
USTRUCT(BlueprintType)
struct BLACKSMITHGAME_API FSkyIslandConfig {
	GENERATED_BODY()

	int32 Seed = 7;
	FVector SpawnLocation = FVector::ZeroVector;
	float IslandScale = 1.f;
	float RadiusCm = 2000.f;
	float DepthCm = 2600.f;
	float TopHeightCm = 140.f;
	float Coast = 0.3f;
	float Taper = 0.95f;
	float Crags = 0.32f;
	float Lumps = 0.22f;
	float Spikes = 0.75f;
	float Strata = 0.6f;
	int32 Layers = 9;
	float BlendStart = 0.2f;
	float BlendEnd = 0.45f;
	int32 Segments = 128;
	int32 Rings = 48;

	int32 CavernCount = 3;
	float CavernSizeCm = 420.f;
	float TunnelWidthCm = 320.f;

	bool bHasWater = true;
	int32 RiverCount = 2;
	float RiverWidthCm = 240.f;
	float WaterfallLengthCm = 3000.f;

	// Hard-clamped ankle-deep wading depth (cm) — no swimming
	float MinWadingDepthCm = 20.f;
	float MaxWadingDepthCm = 30.f;
	//=============================================================================
}; //
//=================================================================================
// Struct, Cavern Room Data
//---------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct BLACKSMITHGAME_API FCavernRoomData {
	GENERATED_BODY()

	FVector Center = FVector::ZeroVector;
	float Radius = 420.f;
	float Height = 320.f;
	//=============================================================================
}; //
//=================================================================================
// Struct, River Track Data
//---------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct BLACKSMITHGAME_API FRiverTrackData {
	GENERATED_BODY()

	TArray<FVector> Points;
	TArray<float> Widths;
	TArray<float> Depths; // Clamped 20..30 cm (tapered at lip)
	FVector LipPoint = FVector::ZeroVector;
	FVector OutDir = FVector::ForwardVector;
	//=============================================================================
}; //
//=================================================================================
// Struct, Ribbon Mesh Buffer
//---------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct BLACKSMITHGAME_API FRibbonMeshBuffer {
	GENERATED_BODY()

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> UV0;
	TArray<FLinearColor> Colors; // R = foam, G = solidity
	//=============================================================================
}; //
//=================================================================================
// Class, Sky Island Runtime Actor
//---------------------------------------------------------------------------------
// Spawns and builds deterministic sky islands at runtime without boolean stalls
UCLASS(Blueprintable)
class BLACKSMITHGAME_API ASkyIslandRuntimeActor : public AActor {
	GENERATED_BODY()

public:
	//=============================================================================
	// Constructor & Components
	//-----------------------------------------------------------------------------
	ASkyIslandRuntimeActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland")
	FSkyIslandConfig Config;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SkyIsland")
	TObjectPtr<UProceduralMeshComponent> IslandMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SkyIsland")
	TObjectPtr<UProceduralMeshComponent> WaterfallMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland|Materials")
	TObjectPtr<UMaterialInterface> GrassMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland|Materials")
	TObjectPtr<UMaterialInterface> RockMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SkyIsland|Materials")
	TObjectPtr<UMaterialInterface> WaterfallMaterial;
	//=============================================================================
	// Blueprint Functions
	//-----------------------------------------------------------------------------
	UFUNCTION(BlueprintCallable, Category = "SkyIsland")
	void GenerateSkyIsland(int32 Seed, bool bWater, FSkyIslandVec3 Location, float Scale);

	UFUNCTION(BlueprintCallable, Category = "SkyIsland")
	void GenerateAsync();

	// Gameplay query: returns wading depth (20-30 cm) or 0 if dry (no swimming)
	UFUNCTION(BlueprintCallable, Category = "SkyIsland|Water")
	float SampleWadingDepthAtLocation(const FVector& WorldLocation) const;
	//=============================================================================

protected:
	virtual void BeginPlay() override;

private:
	//=============================================================================
	// Member Fields
	//-----------------------------------------------------------------------------
	UPROPERTY()
	TArray<TObjectPtr<USplineComponent>> RiverSplines;

	TArray<FRiverTrackData> GeneratedRivers;
	uint64 GenerationToken = 0;
	//=============================================================================
	// Internal Generation Helpers
	//-----------------------------------------------------------------------------
	void BuildIslandData(
		const FSkyIslandConfig& Cfg,
		TArray<FVector>& OutVerts,
		TArray<int32>& OutTopTris,
		TArray<int32>& OutRockTris,
		TArray<FCavernRoomData>& OutRooms,
		TArray<FRiverTrackData>& OutRivers,
		FRibbonMeshBuffer& OutWaterfall) const;

	void ApplyGeneratedData(
		uint64 Token,
		FVector TargetLocation,
		float AppliedScale,
		TArray<FVector>&& Verts,
		TArray<int32>&& TopTris,
		TArray<int32>&& RockTris,
		TArray<FRiverTrackData>&& Rivers,
		FRibbonMeshBuffer&& Waterfall);
	//=============================================================================
}; //
//=================================================================================
// End of GenerateSkyIsland.h
//=================================================================================