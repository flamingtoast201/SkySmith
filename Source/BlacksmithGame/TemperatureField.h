// ============================================================================
// TemperatureField.h
// The world as 1 km cubes, each with one fixed base temperature.
// Pure data: the seed decides everything, and nothing changes after creation.
// ============================================================================
#pragma once

// ============================================================================
// Libraries
// ============================================================================
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "TemperatureField.generated.h"

// ============================================================================
// Class, UTemperatureField
// ============================================================================
UCLASS(BlueprintType)
class BLACKSMITHGAME_API UTemperatureField : public UObject {
	GENERATED_BODY()

public:
	// Function Static, NewTemperatureField
	// ------------------------------------------------------------------------
	// Makes a finished field. Save the result in a variable, or Unreal will
	// garbage collect it.
	UFUNCTION(BlueprintCallable, Category = "Temperature Field", meta = (DefaultToSelf = "Owner"))
	static UTemperatureField* NewTemperatureField(UObject* Owner, const int32& Seed);

	// Function, GetGlobalTemp
	// ------------------------------------------------------------------------
	// Base temperature (F) of the cube this world location is in.
	UFUNCTION(BlueprintPure, Category = "Temperature Field")
	float GetGlobalTemp(const FVector& Location) const { return GetTempAtCube(GetCubeAt(Location)); }

	// Function, GetTempAtCube
	// ------------------------------------------------------------------------
	UFUNCTION(BlueprintPure, Category = "Temperature Field")
	float GetTempAtCube(const FIntVector& Cube) const;

	// Function, GetCubeAt
	// ------------------------------------------------------------------------
	// Which cube a world location is in. Cube 0,0,0 starts at the world origin.
	UFUNCTION(BlueprintPure, Category = "Temperature Field")
	FIntVector GetCubeAt(const FVector& Location) const;

	// Function, GetCubeBounds
	// ------------------------------------------------------------------------
	// The box a cube fills. The island spawner places its island inside this.
	UFUNCTION(BlueprintPure, Category = "Temperature Field")
	FBox GetCubeBounds(const FIntVector& Cube) const;

	// Function, GetTempColor
	// ------------------------------------------------------------------------
	// Ice blue at TempMin, burning red at TempMax.
	UFUNCTION(BlueprintPure, Category = "Temperature Field")
	FColor GetTempColor(const float& Temp) const;

	// Function, UpdateGrid
	// ------------------------------------------------------------------------
	// Testing only. Draws the cube edges around a location, and redraws only
	// when you enter a new cube or flip bDrawEdges. True = something changed.
	// Clearing the grid also clears any other persistent debug lines.
	UFUNCTION(BlueprintCallable, Category = "Temperature Field")
	bool UpdateGrid(const FVector& Location, const bool& bDrawEdges, const int32& Range);

	// Function Override, GetWorld
	// ------------------------------------------------------------------------
	virtual UWorld* GetWorld() const override;

	// Settings, read only so the grid stays constant
	// ------------------------------------------------------------------------
	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	int32 WorldSeed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	double CubeSize = 100000.0;		// 1 km in Unreal units (cm)

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	float TempMin = -80.f;

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	float TempMax = 120.f;

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	int32 Lattice = 200;			// cubes per wave of noise: bigger = calmer world

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	int32 Octaves = 2;				// finer waves layered on top

	UPROPERTY(BlueprintReadOnly, Category = "Temperature Field")
	float HeatBias = 0.55f;			// lower = hotter world, 1 = no lean

private:
	// The noise's shuffle, made once from the seed
	TArray<int32> Perm;

	// Only used by UpdateGrid, never by the temperatures
	FIntVector DrawnCube = FIntVector(0, 0, 0);
	int32 DrawnRange = 0;
	bool bHasUpdated = false;
	bool bEdgesDrawn = false;
};

// ============================================================================
// End of File
// ============================================================================
