#include "HiggsEditorLib.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Modules/ModuleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialParameterCollection.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, HiggsNHEditor);

static void SaveAsset(UObject* Obj)
{
	UPackage* Pkg = Obj->GetPackage();
	Pkg->MarkPackageDirty();
	const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Pkg, Obj, *File, Args);
}

UPhysicsAsset* UHiggsEditorLib::CreateVehiclePhysicsAsset(USkeletalMesh* Mesh)
{
	if (!Mesh) return nullptr;
	const FString PkgName = FPackageName::GetLongPackagePath(Mesh->GetPackage()->GetName()) / (Mesh->GetName() + TEXT("_PhysicsAsset"));
	UPackage* Pkg = CreatePackage(*PkgName);
	UPhysicsAsset* PA = LoadObject<UPhysicsAsset>(nullptr, *(PkgName + TEXT(".") + FPackageName::GetShortName(PkgName)), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (PA && PA->SkeletalBodySetups.Num() > 0)
	{
		// Rebuilding in place leaves the asset's internal arrays inconsistent (CreateFromSkeletalMesh asserts): reuse it.
		Mesh->SetPhysicsAsset(PA);
		SaveAsset(Mesh);
		return PA;
	}
	if (!PA) PA = NewObject<UPhysicsAsset>(Pkg, *FPackageName::GetShortName(PkgName), RF_Public | RF_Standalone | RF_Transactional);

	FPhysAssetCreateParams Params;
	Params.GeomType = EFG_SingleConvexHull;
	Params.VertWeight = EVW_DominantWeight;
	Params.MinBoneSize = 20.f;
	Params.bBodyForAll = false;
	Params.bCreateConstraints = false;
	FText Err;
	if (!FPhysicsAssetUtils::CreateFromSkeletalMesh(PA, Mesh, Params, Err, true, false))
	{
		UE_LOG(LogTemp, Error, TEXT("Physics asset for %s failed: %s"), *Mesh->GetName(), *Err.ToString());
		return nullptr;
	}
	FAssetRegistryModule::AssetCreated(PA);
	SaveAsset(PA);
	SaveAsset(Mesh);
	UE_LOG(LogTemp, Display, TEXT("Physics asset %s: %d bodies"), *PA->GetName(), PA->SkeletalBodySetups.Num());
	return PA;
}

void UHiggsEditorLib::SetComplexAsSimpleCollision(UStaticMesh* Mesh)
{
	if (!Mesh) return;
	Mesh->CreateBodySetup();
	Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
	Mesh->GetBodySetup()->InvalidatePhysicsData();
	Mesh->GetBodySetup()->CreatePhysicsMeshes();
	SaveAsset(Mesh);
}

void UHiggsEditorLib::ConnectClearCoat(UMaterial* Material, UMaterialExpression* Coat, UMaterialExpression* CoatRoughness)
{
	if (!Material) return;
	UMaterialEditorOnlyData* D = Material->GetEditorOnlyData();
	if (Coat) D->ClearCoat.Connect(0, Coat);
	if (CoatRoughness) D->ClearCoatRoughness.Connect(0, CoatRoughness);
	Material->MarkPackageDirty();
}

void UHiggsEditorLib::SetCollectionParameter(UMaterialExpressionCollectionParameter* Node, UMaterialParameterCollection* Collection, FName Name)
{
	if (!Node || !Collection) return;
	Node->Collection = Collection;
	Node->ParameterName = Name;
	Node->ParameterId = Collection->GetParameterId(Name);
	UE_LOG(LogTemp, Display, TEXT("Collection param %s -> %s"), *Name.ToString(), *Node->ParameterId.ToString());
}

void UHiggsEditorLib::EnsureScalarParameter(UMaterialParameterCollection* Collection, FName Name, float Default)
{
	if (!Collection) return;
	for (const FCollectionScalarParameter& P : Collection->ScalarParameters) if (P.ParameterName == Name) return;
	FCollectionScalarParameter P;   // the constructor assigns a fresh GUID
	P.ParameterName = Name;
	P.DefaultValue = Default;
	Collection->ScalarParameters.Add(P);
	Collection->PostEditChange();
	SaveAsset(Collection);
}
