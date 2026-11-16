#include "Game/Roads.h"
#include "Game/FoundationPanels.h"

bool FRoadSet::NearestSocket(const FVector3d& P,double Radius,FVector3d& Out) const
{
	bool Found=NearestEnd(P,Radius,Out);double Best=Found?FVector3d::Dist(P,Out):Radius;
	for(const auto& R:Items)
	{
		const auto D=R.End-R.Start;const double Run=R.Run();
		if(Run<8)continue;
		const double T=FMath::RoundToDouble((P-R.Start).Dot(D)/D.SizeSquared()*Run/FoundationPanels::Pitch)*FoundationPanels::Pitch/Run;
		if(T*R.Length()<Roads::MinLength-.001||(1-T)*R.Length()<Roads::MinLength-.001)continue;
		const auto Q=R.Start+D*T;const double Dist=FVector3d::Dist(Q,P);
		if(Dist<=Best){Best=Dist;Out=Q;Found=true;}
	}
	return Found;
}

bool FRoadSet::ConnectionSplits(const FRoad& R,TArray<uint32>& Splits,FString& Why) const
{
	Splits.Reset();const auto D=R.End-R.Start;const double Len=D.Length();
	if(Len<.5||R.bFloorLink){Why=TEXT("invalid navigation span");return false;}
	for(const auto& Old:Items)
	{
		const auto E=Old.End-Old.Start;const double L=E.Length();if(L<.5)continue;
		const auto Up=((R.Start+R.End+Old.Start+Old.End)*.25).GetSafeNormal();
		const auto FlatD=D-Up*D.Dot(Up),FlatE=E-Up*E.Dot(Up),X=FlatE.GetSafeNormal();
		const double FlatLength=FlatE.Length();
		if(FMath::Abs(FlatD.GetSafeNormal().Dot(X))>.99999)
		{
			const double A=(R.Start-Old.Start).Dot(X),B=(R.End-Old.Start).Dot(X);
			const double Lo=FMath::Max(0.,FMath::Min(A,B)),Hi=FMath::Min(FlatLength,FMath::Max(A,B));
			if(Hi-Lo>.1&&FMath::Abs((R.Start-Old.Start).Dot(Up.Cross(X)))<(R.Width+Old.Width)*.5-.05)
			{
				const double Z0=(R.Start+D*((Lo-A)/(B-A))-(Old.Start+E*(Lo/FlatLength))).Dot(Up);
				const double Z1=(R.Start+D*((Hi-A)/(B-A))-(Old.Start+E*(Hi/FlatLength))).Dot(Up);
				if(FMath::Min(FMath::Abs(Z0),FMath::Abs(Z1))<3||Z0*Z1<=0)
				{Why=TEXT("this span overlaps an existing navigation surface");return false;}
			}
		}
		for(const auto& P:{R.Start,R.End})
		{
			if(P.Equals(Old.Start,.05)||P.Equals(Old.End,.05))continue;
			const double T=(P-Old.Start).Dot(E)/E.SizeSquared();
			if(T<=0||T>=1||FVector3d::Dist(P,Old.Start+E*T)>.05)continue;
			if(T*L<Roads::MinLength-.001||(1-T)*L<Roads::MinLength-.001)
			{Why=TEXT("branch would leave a span shorter than 4 m; use the nearby endpoint");return false;}
			if(Splits.Contains(Old.Id)){Why=TEXT("use the existing span between these sockets");return false;}
			Splits.Add(Old.Id);
		}
		const double Den=D.Cross(E).Dot(Up);
		if(FMath::Abs(Den)>1e-6)
		{
			const auto Delta=Old.Start-R.Start;
			const double T=Delta.Cross(E).Dot(Up)/Den,S=Delta.Cross(D).Dot(Up)/Den;
			if(T>=-.001&&T<=1.001&&S>=-.001&&S<=1.001)
			{
				const double Gap=FVector3d::Dist(R.Start+D*T,Old.Start+E*S);
				if(Gap<3&&(T>.001&&T<.999))
				{Why=TEXT("end the new span at the crossing to create a junction");return false;}
				if(Gap>.05&&Gap<3&&(T<=.001||T>=.999))
				{Why=TEXT("match the existing socket height before connecting this ramp");return false;}
			}
		}
	}
	return true;
}

uint32 FRoadSet::AddConnected(const FRoad& R,TArray<uint32>& Changed,FString& Why)
{
	Changed.Reset();TArray<uint32> Splits;
	if(!ConnectionSplits(R,Splits,Why)||uint64(NextId)+Splits.Num()+1>=0x80000000ull)return 0;
	// Every cut is validated before mutation. Keep the old identity on its first half,
	// preserve lane/grade settings, and charge only for the newly built branch.
	for(uint32 Id:Splits)
	{
		const int32 I=Items.IndexOfByPredicate([Id](const auto& Old){return Old.Id==Id;});
		const FRoad Original=Items[I];const auto D=Original.End-Original.Start;
		FVector3d Cut=Original.Start;
		for(const auto& P:{R.Start,R.End})
		{
			const double T=(P-Original.Start).Dot(D)/D.SizeSquared();
			if(T>0&&T<1&&FVector3d::Dist(P,Original.Start+D*T)<.05){Cut=Original.Start+D*T;break;}
		}
		Items[I].End=Cut;FRoad Other=Original;Other.Id=NextId++;Other.Start=Cut;
		Changed.Add(Id);Changed.Add(Other.Id);Items.Add(Other);
	}
	FRoad Added=R;Added.Id=NextId++;Items.Add(Added);Changed.Add(Added.Id);
	// Add/Remove own the global revision allocator. A single add/remove of the new record
	// would expose intermediate topology, so commit the entire replacement through one helper.
	CommitConnections();
	return Added.Id;
}
