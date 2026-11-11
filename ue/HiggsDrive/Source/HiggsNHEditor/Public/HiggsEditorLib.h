#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HiggsEditorLib.generated.h"

class USkeletalMesh;
class UPhysicsAsset;
class UStaticMesh;
class UMaterial;
class UMaterialExpression;
class UMaterialExpressionCollectionParameter;
class UMaterialParameterCollection;

/** Editor helpers the Python setup scripts can't do through the stock API. */
UCLASS()
class HIGGSNHEDITOR_API UHiggsEditorLib : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Create (or rebuild) <Mesh>_PhysicsAsset next to the mesh: one convex hull on the root bone, nothing on the wheel bones. */
	UFUNCTION(BlueprintCallable, Category = "Higgs")
	static UPhysicsAsset* CreateVehiclePhysicsAsset(USkeletalMesh* Mesh);

	/** Use the render mesh as collision (drivable road decks). */
	UFUNCTION(BlueprintCallable, Category = "Higgs")
	static void SetComplexAsSimpleCollision(UStaticMesh* Mesh);

	/** Wire clear-coat inputs (hidden from Python's MaterialProperty enum). */
	UFUNCTION(BlueprintCallable, Category = "Higgs")
	static void ConnectClearCoat(UMaterial* Material, UMaterialExpression* Coat, UMaterialExpression* CoatRoughness);

	/** Make sure Collection has a scalar parameter Name (with a valid GUID). */
	UFUNCTION(BlueprintCallable, Category = "Higgs")
	static void EnsureScalarParameter(UMaterialParameterCollection* Collection, FName Name, float Default);

	/** Point a collection-parameter node at Collection.Name (sets the parameter GUID, which Python can't). */
	UFUNCTION(BlueprintCallable, Category = "Higgs")
	static void SetCollectionParameter(UMaterialExpressionCollectionParameter* Node, UMaterialParameterCollection* Collection, FName Name);
};
