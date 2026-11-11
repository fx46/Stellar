// Spatial and ID indexes of the structure set and the factory: every indexed query must give
// exactly what a brute-force scan gives, through adds, removals, moves and save/load.
// Run with the rest: Automation RunTests Stellar

#include "Misc/AutomationTest.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Game/Factory.h"
#include "Game/Structures.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags IndexFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** On the 1000 km planet, near the pole: real planet-frame magnitudes and curvature. */
	constexpr double IndexRadius = 1000000.0;

	FVector3d Ground(double X, double Y, double Lift = 0)
	{
		return FVector3d(X, Y, IndexRadius).GetSafeNormal() * (IndexRadius + Lift);
	}

	FVector3d Heading(const FVector3d& Up, double YawDeg)
	{
		const FVector3d East = FVector3d(0, 1, 0).Cross(Up).GetSafeNormal() * -1.0; // roughly +X on the tangent plane
		const FVector3d North = Up.Cross(East);
		const double A = FMath::DegreesToRadians(YawDeg);
		return (East * FMath::Cos(A) + North * FMath::Sin(A)).GetSafeNormal();
	}

	/** A few hundred mixed structures on a grid (some interpenetrating, which the set allows) plus docked chains. */
	void Populate(FStructureSet& Set)
	{
		for (int32 I = 0; I < 20; I++)
			for (int32 J = 0; J < 20; J++)
			{
				const EStructureType Type = EStructureType((I * 7 + J * 3) % int32(EStructureType::Count));
				const FVector3d P = Ground(I * 9.0 - 90, J * 9.0 - 90, FStructureSet::Lift(Type));
				Set.Add(Type, P, P.GetSafeNormal(), Heading(P.GetSafeNormal(), ((I * 13 + J * 5) % 24) * 15.0));
			}
		// Depot -> refinery -> depot, docked along the chain's heading (the test site's layout).
		for (int32 C = 0; C < 30; C++)
		{
			const FVector3d Base = Ground(C * 20.0 - 300, 150);
			const FVector3d Up = Base.GetSafeNormal(), Fwd = Heading(Up, C * 15.0);
			Set.Add(EStructureType::Depot, Base + Fwd * -7 + Up * 0.7, Up, Fwd);
			Set.Add(EStructureType::Refinery, Base + Up * 0.7, Up, Fwd);
			Set.Add(EStructureType::Depot, Base + Fwd * 7 + Up * 0.7, Up, -Fwd);
		}
	}

	/** The all-pairs relink the factory used before it bucketed ports, in the same order. */
	TArray<FPortLink> BruteLinks(const FFactory& Factory, const FStructureSet& Set)
	{
		struct FPlaced
		{
			FPortRef Ref;
			EPortKind Kind;
			FVector3d Position, Normal, Up;
		};
		TArray<FPlaced> Ports;
		for (const FFactoryNode& N : Factory.Nodes())
			for (const FStructure& S : Set.All())
				if (S.Id == N.Id)
				{
					const TArray<FPortSpec> Specs = FFactory::PortsOf(S.Type);
					for (int32 I = 0; I < Specs.Num(); I++)
					{
						FPlaced P{{N.Id, uint8(I)}, Specs[I].Kind, FVector3d::ZeroVector, FVector3d::ZeroVector, S.Up};
						FFactory::PortFrame(S, Specs[I], P.Position, P.Normal);
						Ports.Add(P);
					}
				}
		TArray<FPortLink> Links;
		for (const FPlaced& A : Ports)
			for (const FPlaced& B : Ports)
			{
				const bool bSupplies = A.Kind == EPortKind::Output || A.Kind == EPortKind::Storage;
				const bool bAccepts = B.Kind == EPortKind::Input || B.Kind == EPortKind::Storage;
				if (A.Ref.Structure == B.Ref.Structure || !bSupplies || !bAccepts || (A.Kind == EPortKind::Storage && B.Kind == EPortKind::Storage))
					continue;
				const FVector3d D = B.Position - A.Position;
				const double Height = D.Dot(A.Up);
				if ((D - A.Up * Height).Length() <= FFactory::DockAcross && FMath::Abs(Height) <= FFactory::DockHeight && A.Normal.Dot(B.Normal) <= -0.8)
					Links.Add({A.Ref, B.Ref});
			}
		return Links;
	}
} // namespace

class FIndexCompare
{
public:
	FAutomationTestBase& Test;
	explicit FIndexCompare(FAutomationTestBase& InTest) : Test(InTest) {}

	/** Indexed against brute force (the same set with its index off), over many random queries. */
	void Queries(const FStructureSet& Indexed, const TCHAR* Stage)
	{
		FStructureSet Brute = Indexed;
		Brute.SetSpatialIndex(false);
		FRandomStream Rng(1234);
		int32 Mismatches = 0, Hits = 0;
		uint32 MaxId = 0;
		for (const FStructure& S : Indexed.All())
		{
			MaxId = FMath::Max(MaxId, S.Id);
			const FStructure* Linear = Indexed.All().FindByPredicate([&](const FStructure& X) { return X.Id == S.Id; });
			Mismatches += Indexed.Find(S.Id) != Linear;
		}
		for (uint32 Id = 0; Id <= MaxId + 3; Id++)
		{
			const FStructure* Linear = Indexed.All().FindByPredicate([&](const FStructure& X) { return X.Id == Id; });
			Mismatches += Indexed.Find(Id) != Linear;
		}
		for (int32 Q = 0; Q < 600; Q++)
		{
			const FVector3d P = Ground(Rng.FRandRange(-340, 140), Rng.FRandRange(-120, 190), Rng.FRandRange(-2, 16));
			const FVector3d Dir = Rng.GetUnitVector();
			auto IdOf = [](const FStructure* S) { return S != nullptr ? S->Id : 0u; };

			const uint32 At = IdOf(Indexed.At(P)), AtBrute = IdOf(Brute.At(P));
			Hits += At != 0;
			Mismatches += At != AtBrute;
			Mismatches += IdOf(Indexed.At(P, 1.5)) != IdOf(Brute.At(P, 1.5));

			for (double Limit : {1e30, 40.0, 3.0, -0.5})
				Mismatches += Indexed.Distance(P, Limit) != Brute.Distance(P, Limit);

			for (double Reach : {5.0, 30.0, 400.0})
			{
				FVector3d HitA = FVector3d::ZeroVector, HitB = FVector3d::ZeroVector;
				const bool bA = Indexed.Trace(P, Dir, Reach, HitA), bB = Brute.Trace(P, Dir, Reach, HitB);
				Mismatches += bA != bB || (bA && HitA != HitB);
			}

			const EStructureType Type = EStructureType(Rng.RandHelper(int32(EStructureType::Count)));
			const FVector3d Up = P.GetSafeNormal(), Fwd = Heading(Up, Rng.FRandRange(0, 360));
			Mismatches += Indexed.Overlaps(Type, P, Fwd) != Brute.Overlaps(Type, P, Fwd);
			Mismatches += IdOf(Indexed.Nearest(EStructureType::FoundationPad, P, 32)) != IdOf(Brute.Nearest(EStructureType::FoundationPad, P, 32));
		}
		Test.TestEqual(FString::Printf(TEXT("%s: indexed queries equal brute force"), Stage), Mismatches, 0);
		Test.TestTrue(FString::Printf(TEXT("%s: the queries actually hit structures (%d)"), Stage, Hits), Hits > 10);
	}

	void Links(FFactory& Factory, const FStructureSet& Set, const TCHAR* Stage, int32 MinLinks)
	{
		Factory.Sync(Set);
		const TArray<FPortLink> Expected = BruteLinks(Factory, Set);
		bool bSame = Expected.Num() == Factory.Links().Num();
		for (int32 I = 0; bSame && I < Expected.Num(); I++)
			bSame = Expected[I].From == Factory.Links()[I].From && Expected[I].To == Factory.Links()[I].To;
		Test.TestTrue(FString::Printf(TEXT("%s: bucketed links equal all-pairs links, in order (%d)"), Stage, Expected.Num()), bSame);
		Test.TestTrue(FString::Printf(TEXT("%s: enough docked links to mean something"), Stage), Expected.Num() >= MinLinks);
		int32 Wrong = 0;
		for (const FFactoryNode& N : Factory.Nodes())
			Wrong += Factory.Find(N.Id) == nullptr || Factory.Find(N.Id)->Id != N.Id;
		for (const FStructure& S : Set.All())
			Wrong += (Factory.Find(S.Id) != nullptr) != FFactory::HasNode(S.Type);
		Test.TestEqual(FString::Printf(TEXT("%s: factory finds every node by ID"), Stage), Wrong, 0);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarIndexEqualsBruteForce, "Stellar.Game.IndexEqualsBruteForce", IndexFlags)
bool FStellarIndexEqualsBruteForce::RunTest(const FString&)
{
	FIndexCompare Compare(*this);
	FStructureSet Set;
	Populate(Set);
	TestEqual(TEXT("populated"), Set.All().Num(), 490);
	{
		// A query of unbounded reach (Distance's default limit) scans the list instead of walking cells.
		const double T0 = FPlatformTime::Seconds();
		Set.Distance(Ground(0, 0, 5));
		TestTrue(TEXT("an unbounded distance query returns promptly"), FPlatformTime::Seconds() - T0 < 0.5);
	}
	FFactory Factory;
	Compare.Queries(Set, TEXT("fresh"));
	Compare.Links(Factory, Set, TEXT("fresh"), 60);

	// Remove every third structure (shifts every later index).
	TArray<uint32> Ids;
	for (const FStructure& S : Set.All())
		Ids.Add(S.Id);
	for (int32 I = 0; I < Ids.Num(); I += 3)
		TestTrue(TEXT("removes"), Set.Remove(Ids[I]));
	TestFalse(TEXT("a removed ID is gone"), Set.Remove(Ids[0]));
	TestTrue(TEXT("a removed ID is not found"), Set.Find(Ids[0]) == nullptr);
	Compare.Queries(Set, TEXT("after removals"));
	Compare.Links(Factory, Set, TEXT("after removals"), 15);

	// Move some across hash cells, and some into docking with each other.
	for (int32 I = 1; I < Ids.Num(); I += 7)
		if (const FStructure* S = Set.Find(Ids[I]))
		{
			const FVector3d P = Ground(-200 + I * 0.7, -40 + (I % 11) * 3.0, FStructureSet::Lift(S->Type));
			TestTrue(TEXT("relocates"), Set.Relocate(Ids[I], P, P.GetSafeNormal(), Heading(P.GetSafeNormal(), I * 15.0)));
		}
	Compare.Queries(Set, TEXT("after moves"));
	Compare.Links(Factory, Set, TEXT("after moves"), 1);

	// Save and load: the index is derived, rebuilt on load.
	FBufferArchive Out;
	Set.Serialize(Out);
	Factory.Serialize(Out);
	FMemoryReader In(Out);
	FStructureSet LoadedSet;
	FFactory LoadedFactory;
	LoadedSet.Serialize(In);
	LoadedFactory.Serialize(In);
	TestFalse(TEXT("reads back"), In.IsError());
	TestEqual(TEXT("same count"), LoadedSet.All().Num(), Set.All().Num());
	Compare.Queries(LoadedSet, TEXT("after load"));
	Compare.Links(LoadedFactory, LoadedSet, TEXT("after load"), 1);
	for (const FFactoryNode& N : Factory.Nodes())
		TestTrue(TEXT("loaded factory finds every saved node"), LoadedFactory.Find(N.Id) != nullptr);

	// New IDs keep coming after a load, and the index takes them.
	const uint32 Fresh = LoadedSet.Add(EStructureType::Depot, Ground(500, 500, 0.7), Ground(500, 500).GetSafeNormal(), Heading(Ground(500, 500).GetSafeNormal(), 0));
	TestTrue(TEXT("a fresh structure is found"), LoadedSet.Find(Fresh) != nullptr && LoadedSet.At(Ground(500, 500, 2)) == LoadedSet.Find(Fresh));
	return true;
}

#endif
