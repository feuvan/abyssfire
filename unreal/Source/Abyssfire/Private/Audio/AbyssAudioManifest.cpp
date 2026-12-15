#include "Audio/AbyssAudioManifest.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <string>

#include "abyss/base/Enums.h"
#include "abyss/base/Json.h"
#include "abyss/data/AudioData.h"

#include "Abyssfire.h"
#include "Framework/AbyssText.h"
#include "Vfx/AbyssUniqueVfxRules.h"
#include "World/AbyssBreachPresentationRules.h"

namespace AbyssAudioManifestPrivate
{
	const TCHAR* const RootPath = TEXT("/Game/Abyssfire/Audio");

	FName JsonName(const abyss::JsonValue& Value)
	{
		const std::string_view Text = Value.AsString();
		return Text.empty() ? NAME_None : FName(AbyssText::ToFString(Text));
	}

	float JsonFloat(const abyss::JsonValue& Value, float Default)
	{
		return Value.IsNumber() ? static_cast<float>(Value.AsDouble(Default)) : Default;
	}

	TArray<FName> JsonNames(const abyss::JsonValue& Array)
	{
		TArray<FName> Out;
		for (const abyss::JsonValue& Item : Array.Items())
		{
			const FName Name = JsonName(Item);
			if (!Name.IsNone())
			{
				Out.Add(Name);
			}
		}
		return Out;
	}

	void ReadDuck(const abyss::JsonValue& Json, FAbyssDuckDef& Out)
	{
		if (!Json.IsObject())
		{
			return;
		}
		Out.Db = JsonFloat(Json.Get("db"), Out.Db);
		Out.InSec = FMath::Max(0.f, JsonFloat(Json.Get("inSec"), Out.InSec));
		Out.OutSec = FMath::Max(0.f, JsonFloat(Json.Get("outSec"), Out.OutSec));
	}

	void ReadStemObject(const abyss::JsonValue& Stems, FName (&OutStems)[4])
	{
		if (!Stems.IsObject())
		{
			return;
		}
		for (const abyss::JsonMember& Entry : Stems.Members())
		{
			const FName Asset = JsonName(Entry.value);
			if (Asset.IsNone())
			{
				continue;
			}
			const FString KeyLower = AbyssText::ToFString(Entry.key).ToLower();
			if (KeyLower == TEXT("ambient"))         OutStems[0] = Asset;
			else if (KeyLower == TEXT("tension"))    OutStems[1] = Asset;
			else if (KeyLower == TEXT("percussion")) OutStems[2] = Asset;
			else if (KeyLower == TEXT("choir"))      OutStems[3] = Asset;
		}
	}

	FString PascalCase(const FString& Snake)
	{
		TArray<FString> Words;
		Snake.ParseIntoArray(Words, TEXT("_"), /*InCullEmpty*/ true);
		FString Out;
		for (const FString& Word : Words)
		{
			Out += Word.Left(1).ToUpper() + Word.Mid(1);
		}
		return Out;
	}
}

FSoftObjectPath FAbyssAudioManifest::MakeAssetPath(const FString& Folder, FName Name)
{
	const FString AssetName = Name.ToString();
	return FSoftObjectPath(FString::Printf(TEXT("%s/%s/%s.%s"), AbyssAudioManifestPrivate::RootPath, *Folder, *AssetName,
		*AssetName));
}

FName FAbyssAudioManifest::ConventionalMusicAsset(FName TrackKey)
{
	return FName(TEXT("SW_MUS_") + AbyssAudioManifestPrivate::PascalCase(TrackKey.ToString()));
}

void FAbyssAudioManifest::MakeDefaults(const abyss::AudioTables* CoreCues)
{
	*this = FAbyssAudioManifest();

	if (CoreCues != nullptr)
	{
		for (const abyss::AudioCueDef& Def : CoreCues->cues)
		{
			FAbyssAudioCueDef Cue;
			Cue.Id = FName(AbyssText::ToFString(abyss::EnumName(Def.id)));
			for (const std::string& Asset : Def.assets)
			{
				Cue.Assets.Add(FName(AbyssText::ToFString(Asset)));
			}
			Cue.Variants = FMath::Max(1, Def.variants);
			for (const abyss::AnimRig Family : Def.families)
			{
				Cue.Families.Add(FName(AbyssText::ToFString(abyss::EnumName(Family))));
			}
			Cue.bUiBus = Def.bus == abyss::AudioBus::Ui;
			Cue.bSpatial = Def.spatial3d;
			Cue.ConcurrencyMax = FMath::Max(1, Def.concurrencyMax);
			Cue.MinRetriggerSec = static_cast<float>(Def.minRetriggerMs / 1000.0);
			Cues.Add(Cue.Id, MoveTemp(Cue));
		}
	}
	if (FAbyssAudioCueDef* Death = Cues.Find(FName(TEXT("monster_death"))))
	{
		for (const TCHAR* Family : { TEXT("Humanoid"), TEXT("Slime") })
		{
			TArray<FName> Layer;
			for (int32 V = 1; V <= 2; ++V)
			{
				Layer.Add(FName(FString::Printf(TEXT("SW_SFX_MonsterDeathVocal_%s_%02d"), Family, V)));
			}
			Death->VocalLayer.Add(FName(*FString(Family).ToLower()), MoveTemp(Layer));
		}
	}

	Stingers.ChapterCardByMood.Add(FName(TEXT("dawn")), FName(TEXT("SW_STG_ChapterCardDawn")));
	Stingers.ChapterCardFallback = FName(TEXT("SW_STG_ChapterCardDawn"));
	Stingers.BossIntro = FName(TEXT("SW_STG_BossIntro"));
	Stingers.Whisper = FName(TEXT("SW_STG_WhisperLoop"));
	Stingers.CutsceneIn = FName(TEXT("SW_STG_CutsceneIn"));

	Ambience.ByTheme.Add(FName(TEXT("plains")), FName(TEXT("SW_AMB_Plains")));
	Ambience.ByTheme.Add(FName(TEXT("forest")), FName(TEXT("SW_AMB_HangwoodRopes")));
	Ambience.ByTheme.Add(FName(TEXT("hangwood")), FName(TEXT("SW_AMB_HangwoodRopes")));
	Ambience.ByTheme.Add(FName(TEXT("mountain")), FName(TEXT("SW_AMB_AnvilBlizzardForge")));
	Ambience.ByTheme.Add(FName(TEXT("desert")), FName(TEXT("SW_AMB_SaltPyreWind")));
	Ambience.ByTheme.Add(FName(TEXT("abyss")), FName(TEXT("SW_AMB_AbyssWound")));
	Ambience.ByTheme.Add(FName(TEXT("sanctuary")), FName(TEXT("SW_AMB_EmberTowerHearth")));
	Ambience.ByTheme.Add(FName(TEXT("heartbeat")), FName(TEXT("SW_AMB_HeartbeatLoop")));
	Ambience.ByZone.Add(FName(TEXT("emerald_plains")), FName(TEXT("SW_AMB_Plains")));
	Ambience.ByZone.Add(FName(TEXT("twilight_forest")), FName(TEXT("SW_AMB_HangwoodRopes")));
	Ambience.ByZone.Add(FName(TEXT("sub_hw_barrow")), FName(TEXT("SW_AMB_HangwoodRopes")));
	Ambience.ByZone.Add(FName(TEXT("anvil_mountains")), FName(TEXT("SW_AMB_AnvilBlizzardForge")));
	Ambience.ByZone.Add(FName(TEXT("sub_dwarf_mine")), FName(TEXT("SW_AMB_AnvilBlizzardForge")));
	Ambience.ByZone.Add(FName(TEXT("scorching_desert")), FName(TEXT("SW_AMB_SaltPyreWind")));
	Ambience.ByZone.Add(FName(TEXT("sub_demon_altar")), FName(TEXT("SW_AMB_SaltPyreWind")));
	Ambience.ByZone.Add(FName(TEXT("abyss_rift")), FName(TEXT("SW_AMB_AbyssWound")));
	Ambience.ByZone.Add(FName(TEXT("ember_tower")), FName(TEXT("SW_AMB_EmberTowerHearth")));

	for (const TCHAR* Surface : { TEXT("grass"), TEXT("dirt"), TEXT("stone"), TEXT("snow"), TEXT("sand"), TEXT("ash"), TEXT("water"), TEXT("wood") })
	{
		TArray<FName>& Variants = Footsteps.Surfaces.Add(FName(Surface));
		const FString Pascal = AbyssAudioManifestPrivate::PascalCase(FString(Surface));
		for (int32 V = 1; V <= 4; ++V)
		{
			Variants.Add(FName(FString::Printf(TEXT("SW_SFX_Footstep_%s_%02d"), *Pascal, V)));
		}
	}
	const TCHAR* const TileSurfaces[][2] = {
		{ TEXT("grass"), TEXT("grass") }, { TEXT("dirt"), TEXT("dirt") }, { TEXT("stone"), TEXT("stone") },
		{ TEXT("camp"), TEXT("dirt") }, { TEXT("water"), TEXT("dirt") }, { TEXT("wall"), TEXT("stone") },
		{ TEXT("campWall"), TEXT("dirt") },
	};
	for (const auto& Pair : TileSurfaces)
	{
		Footsteps.TileSurface.Add(FName(Pair[0]), FName(Pair[1]));
	}
	Footsteps.Notifies.Add(FName(TEXT("FootL")));
	Footsteps.Notifies.Add(FName(TEXT("FootR")));

	// Immersive v0.40: Ember Tower sanctuary plays its warm hearth & antique harp theme.
	TMap<FName, FName>& Tower = ZoneOverrides.Add(FName(TEXT("ember_tower")));
	Tower.Add(FName(TEXT("emerald_plains_explore")), FName(TEXT("ember_tower_hearth")));
	Tower.Add(FName(TEXT("emerald_plains_combat")), FName(TEXT("ember_tower_hearth")));

	// Wave 2: 4-stem adaptive Labyrinth combat track (`labyrinth_combat`) alongside `march`, plus 8 Wave 2 SFX cues.
	{
		FAbyssMusicTrackDef LabTrack;
		LabTrack.Key = FName(TEXT("labyrinth_combat"));
		LabTrack.Asset = FName(TEXT("SW_MUS_LabyrinthStem_Ambient"));
		LabTrack.StemAssets[0] = FName(TEXT("SW_MUS_LabyrinthStem_Ambient"));
		LabTrack.StemAssets[1] = FName(TEXT("SW_MUS_LabyrinthStem_Tension"));
		LabTrack.StemAssets[2] = FName(TEXT("SW_MUS_LabyrinthStem_Percussion"));
		LabTrack.StemAssets[3] = FName(TEXT("SW_MUS_LabyrinthStem_Choir"));
		LabTrack.bLoop = true;
		LabTrack.LengthSec = 32.0f;
		LabTrack.Gain = 1.0f;
		Tracks.Add(LabTrack.Key, LabTrack);

		TMap<FName, FName>& LabyrinthZone = ZoneOverrides.Add(FName(TEXT("abyss_labyrinth")));
		LabyrinthZone.Add(FName(TEXT("abyss_rift_explore")), FName(TEXT("labyrinth_combat")));
		LabyrinthZone.Add(FName(TEXT("abyss_rift_combat")), FName(TEXT("labyrinth_combat")));
		LabyrinthZone.Add(FName(TEXT("emerald_plains_explore")), FName(TEXT("labyrinth_combat")));
		LabyrinthZone.Add(FName(TEXT("emerald_plains_combat")), FName(TEXT("labyrinth_combat")));

		for (const AbyssUniqueVfxRules::FWave2SfxCueSpec& Spec : AbyssUniqueVfxRules::Wave2SfxCues)
		{
			FAbyssAudioCueDef Cue;
			Cue.Id = FName(*AbyssText::ToFString(Spec.CueId));
			Cue.Assets.Add(FName(*AbyssText::ToFString(Spec.DefaultAssetName)));
			Cue.Variants = 1;
			Cue.bUiBus = Spec.bUiBus;
			Cue.bSpatial = Spec.bSpatial3d;
			Cue.ConcurrencyMax = Spec.ConcurrencyMax;
			Cue.MinRetriggerSec = Spec.MinRetriggerSec;
			Cue.Gain = Spec.Gain;
			Cues.Add(Cue.Id, MoveTemp(Cue));
		}
	}

	// Wave 3: 5 Breach Fissure & Armor Tier Forge SFX cues.
	{
		for (const AbyssBreachPresentationRules::FWave3SfxCueSpec& Spec : AbyssBreachPresentationRules::Wave3SfxCues)
		{
			FAbyssAudioCueDef Cue;
			Cue.Id = FName(*AbyssText::ToFString(Spec.CueId));
			Cue.Assets.Add(FName(*AbyssText::ToFString(Spec.DefaultAssetName)));
			Cue.Variants = 1;
			Cue.bUiBus = Spec.bUiBus;
			Cue.bSpatial = Spec.bSpatial3d;
			Cue.ConcurrencyMax = Spec.ConcurrencyMax;
			Cue.MinRetriggerSec = Spec.MinRetriggerSec;
			Cue.Gain = Spec.Gain;
			Cues.Add(Cue.Id, MoveTemp(Cue));
		}
	}

	// Wave 4: 4-stem adaptive Chapter 2 `hangwood_eclipse` track, zone overrides (`twilight_forest`, `sub_hw_barrow`),
	// and all 6 Wave 4 SFX cues matching w4-assets audio_manifest.json.
	{
		FAbyssMusicTrackDef HangwoodTrack;
		HangwoodTrack.Key = FName(TEXT("hangwood_eclipse"));
		HangwoodTrack.Asset = FName(TEXT("SW_MUS_HangwoodStem_Ambient"));
		HangwoodTrack.StemAssets[0] = FName(TEXT("SW_MUS_HangwoodStem_Ambient"));
		HangwoodTrack.StemAssets[1] = FName(TEXT("SW_MUS_HangwoodStem_Tension"));
		HangwoodTrack.StemAssets[2] = FName(TEXT("SW_MUS_HangwoodStem_Percussion"));
		HangwoodTrack.StemAssets[3] = FName(TEXT("SW_MUS_HangwoodStem_Choir"));
		HangwoodTrack.bLoop = true;
		HangwoodTrack.LengthSec = 32.0f;
		HangwoodTrack.Gain = 1.0f;
		Tracks.Add(HangwoodTrack.Key, HangwoodTrack);

		TMap<FName, FName>& TwilightForest = ZoneOverrides.Add(FName(TEXT("twilight_forest")));
		TwilightForest.Add(FName(TEXT("twilight_forest_explore")), FName(TEXT("hangwood_eclipse")));
		TwilightForest.Add(FName(TEXT("twilight_forest_combat")), FName(TEXT("hangwood_eclipse")));
		TwilightForest.Add(FName(TEXT("twilight_forest_boss")), FName(TEXT("hangwood_eclipse")));
		TwilightForest.Add(FName(TEXT("forest_explore")), FName(TEXT("hangwood_eclipse")));
		TwilightForest.Add(FName(TEXT("forest_combat")), FName(TEXT("hangwood_eclipse")));
		TwilightForest.Add(FName(TEXT("boss_volgan")), FName(TEXT("hangwood_eclipse")));

		TMap<FName, FName>& RootBarrow = ZoneOverrides.Add(FName(TEXT("sub_hw_barrow")));
		RootBarrow.Add(FName(TEXT("twilight_forest_explore")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("twilight_forest_combat")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("twilight_forest_boss")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("sub_hw_barrow_explore")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("sub_hw_barrow_combat")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("forest_explore")), FName(TEXT("hangwood_eclipse")));
		RootBarrow.Add(FName(TEXT("forest_combat")), FName(TEXT("hangwood_eclipse")));

		for (const AbyssUniqueVfxRules::FWave4SfxCueSpec& Spec : AbyssUniqueVfxRules::Wave4SfxCues)
		{
			FAbyssAudioCueDef Cue;
			Cue.Id = FName(*AbyssText::ToFString(Spec.CueId));
			Cue.Assets.Add(FName(*AbyssText::ToFString(Spec.DefaultAssetName)));
			Cue.Variants = 1;
			Cue.bUiBus = Spec.bUiBus;
			Cue.bSpatial = Spec.bSpatial3d;
			Cue.ConcurrencyMax = Spec.ConcurrencyMax;
			Cue.MinRetriggerSec = Spec.MinRetriggerSec;
			Cue.Gain = Spec.Gain;
			Cues.Add(Cue.Id, MoveTemp(Cue));
		}
	}

	// Immersive v0.40: Full-campaign Ch3-5 4-stem adaptive suites (`anvil_forge`, `salt_pyre`, `abyss_wound`) + Ember Tower hearth.
	{
		auto Add4StemSuite = [this](const TCHAR* KeyName, const TCHAR* Prefix)
		{
			FAbyssMusicTrackDef Track;
			Track.Key = FName(KeyName);
			Track.Asset = FName(FString::Printf(TEXT("%s_Ambient"), Prefix));
			Track.StemAssets[0] = FName(FString::Printf(TEXT("%s_Ambient"), Prefix));
			Track.StemAssets[1] = FName(FString::Printf(TEXT("%s_Tension"), Prefix));
			Track.StemAssets[2] = FName(FString::Printf(TEXT("%s_Percussion"), Prefix));
			Track.StemAssets[3] = FName(FString::Printf(TEXT("%s_Choir"), Prefix));
			Track.bLoop = true;
			Track.LengthSec = 32.0f;
			Track.Gain = 1.0f;
			Tracks.Add(Track.Key, Track);
		};
		Add4StemSuite(TEXT("anvil_forge"), TEXT("SW_MUS_AnvilStem"));
		Add4StemSuite(TEXT("salt_pyre"), TEXT("SW_MUS_SaltPyreStem"));
		Add4StemSuite(TEXT("abyss_wound"), TEXT("SW_MUS_AbyssStem"));

		FAbyssMusicTrackDef HearthTrack;
		HearthTrack.Key = FName(TEXT("ember_tower_hearth"));
		HearthTrack.Asset = FName(TEXT("SW_MUS_EmberTowerHearth"));
		HearthTrack.bLoop = true;
		HearthTrack.LengthSec = 32.0f;
		HearthTrack.Gain = 1.0f;
		Tracks.Add(HearthTrack.Key, HearthTrack);

		auto OverrideZone = [this](const TCHAR* ZoneName, const TCHAR* TargetSuite)
		{
			TMap<FName, FName>& Map = ZoneOverrides.FindOrAdd(FName(ZoneName));
			const FString Z(ZoneName);
			Map.Add(FName(*(Z + TEXT("_explore"))), FName(TargetSuite));
			Map.Add(FName(*(Z + TEXT("_combat"))), FName(TargetSuite));
			Map.Add(FName(*(Z + TEXT("_boss"))), FName(TargetSuite));
		};
		OverrideZone(TEXT("anvil_mountains"), TEXT("anvil_forge"));
		OverrideZone(TEXT("sub_dwarf_mine"), TEXT("anvil_forge"));
		OverrideZone(TEXT("scorching_desert"), TEXT("salt_pyre"));
		OverrideZone(TEXT("sub_demon_altar"), TEXT("salt_pyre"));
		OverrideZone(TEXT("abyss_rift"), TEXT("abyss_wound"));
	}

	// audio.md 8.3: the Chapter 1 soundtrack (tracks that are packaged and have a menu.jukebox.track.* title).
	const TCHAR* const JukeboxRows[][2] = {
		{ TEXT("menu.jukebox.track.menu"), TEXT("menu_explore") },
		{ TEXT("menu.jukebox.track.emerald_plains.explore"), TEXT("emerald_plains_explore") },
		{ TEXT("menu.jukebox.track.emerald_plains.combat"), TEXT("emerald_plains_combat") },
		{ TEXT("menu.jukebox.track.abyss_rift.explore"), TEXT("abyss_rift_explore") },
	};
	for (const auto& Row : JukeboxRows)
	{
		Jukebox.Tracks.Add(FAbyssJukeboxEntry{ FString(Row[0]), FName(Row[1]) });
	}
}

bool FAbyssAudioManifest::Load(const abyss::AudioTables* CoreCues, FString& OutSource)
{
	MakeDefaults(CoreCues);
	// Audio/Export is the renderer's output (editor / development); Data/ is the staged copy when the build stages it.
	const FString Candidates[] = {
		FPaths::ProjectDir() / TEXT("Data/audio_manifest.json"),
		FPaths::ProjectDir() / TEXT("Audio/Export/audio_manifest.json"),
	};
	for (const FString& Path : Candidates)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
		{
			continue;
		}
		FString Error;
		const std::string_view Text(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
		if (LoadFromJson(Text, CoreCues, Error))
		{
			OutSource = Path;
			return true;
		}
		UE_LOG(LogAbyss, Warning, TEXT("Audio manifest %s rejected: %s"), *Path, *Error);
		MakeDefaults(CoreCues);
	}
	OutSource = TEXT("(defaults: no audio_manifest.json found)");
	return false;
}

bool FAbyssAudioManifest::LoadFromJson(std::string_view Json, const abyss::AudioTables* CoreCues, FString& OutError)
{
	using namespace AbyssAudioManifestPrivate;

	abyss::JsonValue Root;
	abyss::JsonParseError ParseError;
	if (!abyss::ParseJson(Json, Root, &ParseError))
	{
		OutError = FString::Printf(TEXT("JSON error at byte %llu: %s"), static_cast<unsigned long long>(ParseError.offset),
			*AbyssText::ToFString(ParseError.message));
		return false;
	}
	if (!Root.IsObject() || Root.Get("schemaVersion").AsInt(0) != 1)
	{
		OutError = TEXT("not an audio manifest (schemaVersion 1)");
		return false;
	}

	// ---- assets ----
	for (const abyss::JsonMember& Member : Root.Get("assets").Members())
	{
		const abyss::JsonValue& A = Member.value;
		FAbyssAudioAssetDef Def;
		Def.Name = FName(AbyssText::ToFString(Member.key));
		const std::string_view UePath = A.Get("ue").AsString();
		Def.Path = UePath.empty() ? MakeAssetPath(TEXT("SFX"), Def.Name) : FSoftObjectPath(AbyssText::ToFString(UePath));
		Def.Gain = FMath::Max(0.f, JsonFloat(A.Get("gain"), 1.f));
		Def.bLoop = A.Get("loop").AsBool(false);
		Def.LengthSec = JsonFloat(A.Get("lengthSec"), 0.f);
		Def.Channels = A.Get("channels").AsInt(1);
		Assets.Add(Def.Name, MoveTemp(Def));
	}

	// ---- cues (override / extend the core table's asset lists and rules) ----
	for (const abyss::JsonMember& Member : Root.Get("cues").Members())
	{
		const abyss::JsonValue& C = Member.value;
		const FName Id(AbyssText::ToFString(Member.key));
		FAbyssAudioCueDef& Cue = Cues.FindOrAdd(Id);
		Cue.Id = Id;
		if (const TArray<FName> Names = JsonNames(C.Get("assets")); Names.Num() > 0)
		{
			Cue.Assets = Names;
		}
		Cue.Variants = FMath::Max(1, C.Get("variants").AsInt(Cue.Variants));
		if (C.Has("families"))
		{
			Cue.Families = JsonNames(C.Get("families"));
		}
		if (const std::string_view Bus = C.Get("bus").AsString(); !Bus.empty())
		{
			Cue.bUiBus = Bus == "ui";
		}
		if (const std::string_view SpatialMode = C.Get("spatial").AsString(); !SpatialMode.empty())
		{
			Cue.bSpatial = SpatialMode == "3d";
		}
		const abyss::JsonValue& Conc = C.Get("concurrency");
		Cue.ConcurrencyMax = FMath::Max(1, Conc.Get("max").AsInt(Cue.ConcurrencyMax));
		Cue.MinRetriggerSec = FMath::Max(0.f, JsonFloat(Conc.Get("minRetriggerMs"), Cue.MinRetriggerSec * 1000.f) / 1000.f);
		Cue.Gain = FMath::Max(0.f, JsonFloat(C.Get("gain"), Cue.Gain));
		const abyss::JsonValue& Vocal = C.Get("vocalLayer");
		if (Vocal.IsObject())
		{
			Cue.VocalLayer.Reset();
			for (const abyss::JsonMember& Family : Vocal.Get("assets").Members())
			{
				Cue.VocalLayer.Add(FName(AbyssText::ToFString(Family.key)), JsonNames(Family.value));
			}
		}
	}

	// ---- music ----
	for (const abyss::JsonMember& Member : Root.Get("music").Members())
	{
		const abyss::JsonValue& M = Member.value;
		FAbyssMusicTrackDef Track;
		Track.Key = FName(AbyssText::ToFString(Member.key));
		Track.Asset = JsonName(M.Get("asset"));
		if (Track.Asset.IsNone())
		{
			Track.Asset = ConventionalMusicAsset(Track.Key);
		}
		Track.bLoop = M.Get("loop").AsBool(true);
		Track.LengthSec = JsonFloat(M.Get("lengthSec"), 0.f);
		Track.Gain = FMath::Max(0.f, JsonFloat(M.Get("gain"), 1.f));
		// Never stem a non-looping one-shot (e.g. boss victory fanfare); honor only explicit inline stems on looping tracks.
		if (Track.bLoop)
		{
			ReadStemObject(M.Get("stems"), Track.StemAssets);
		}
		const abyss::JsonValue& Credit = M.Get("credit");
		if (Credit.IsObject())
		{
			FAbyssMusicCredit Out;
			Out.Title = AbyssText::ToFString(Credit.Get("title").AsString());
			Out.Author = AbyssText::ToFString(Credit.Get("author").AsString());
			Out.License = AbyssText::ToFString(Credit.Get("license").AsString());
			Out.Url = AbyssText::ToFString(Credit.Get("url").AsString());
			Track.Credit = MoveTemp(Out);
		}
		Tracks.Add(Track.Key, Track);
	}
	// Optional top-level musicStems with an EXPLICIT tracks:[...] list (no name heuristics; never stems loop:false).
	const abyss::JsonValue& TopStems = Root.Get("musicStems");
	if (TopStems.IsObject())
	{
		for (const abyss::JsonMember& Group : TopStems.Members())
		{
			const abyss::JsonValue& TrackList = Group.value.Get("tracks");
			if (!TrackList.IsArray())
			{
				continue;
			}
			FName GroupStems[4];
			const abyss::JsonValue& Sub = Group.value.Get("stems").IsObject() ? Group.value.Get("stems") : Group.value;
			ReadStemObject(Sub, GroupStems);
			if (GroupStems[0].IsNone())
			{
				continue;
			}
			for (const abyss::JsonValue& TrackEntry : TrackList.Items())
			{
				const FName TargetKey = JsonName(TrackEntry);
				if (FAbyssMusicTrackDef* Track = TargetKey.IsNone() ? nullptr : Tracks.Find(TargetKey))
				{
					if (Track->bLoop && !Track->HasStems())
					{
						for (int32 S = 0; S < 4; ++S)
						{
							Track->StemAssets[S] = GroupStems[S];
						}
					}
				}
			}
		}
	}
	if (const FName Menu = JsonName(Root.Get("menuTrack")); !Menu.IsNone())
	{
		MenuTrack = Menu;
	}
	if (Root.Get("zoneOverrides").IsObject())
	{
		ZoneOverrides.Reset();
		for (const abyss::JsonMember& Zone : Root.Get("zoneOverrides").Members())
		{
			TMap<FName, FName>& Table = ZoneOverrides.Add(FName(AbyssText::ToFString(Zone.key)));
			for (const abyss::JsonMember& Row : Zone.value.Members())
			{
				if (const FName To = JsonName(Row.value); !To.IsNone())
				{
					Table.Add(FName(AbyssText::ToFString(Row.key)), To);
				}
			}
		}
		if (!ZoneOverrides.Contains(FName(TEXT("abyss_labyrinth"))))
		{
			TMap<FName, FName>& LabyrinthZone = ZoneOverrides.Add(FName(TEXT("abyss_labyrinth")));
			LabyrinthZone.Add(FName(TEXT("abyss_rift_explore")), FName(TEXT("labyrinth_combat")));
			LabyrinthZone.Add(FName(TEXT("abyss_rift_combat")), FName(TEXT("labyrinth_combat")));
			LabyrinthZone.Add(FName(TEXT("emerald_plains_explore")), FName(TEXT("labyrinth_combat")));
			LabyrinthZone.Add(FName(TEXT("emerald_plains_combat")), FName(TEXT("labyrinth_combat")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("twilight_forest"))))
		{
			TMap<FName, FName>& TwilightForest = ZoneOverrides.Add(FName(TEXT("twilight_forest")));
			TwilightForest.Add(FName(TEXT("twilight_forest_explore")), FName(TEXT("hangwood_eclipse")));
			TwilightForest.Add(FName(TEXT("twilight_forest_combat")), FName(TEXT("hangwood_eclipse")));
			TwilightForest.Add(FName(TEXT("twilight_forest_boss")), FName(TEXT("hangwood_eclipse")));
			TwilightForest.Add(FName(TEXT("forest_explore")), FName(TEXT("hangwood_eclipse")));
			TwilightForest.Add(FName(TEXT("forest_combat")), FName(TEXT("hangwood_eclipse")));
			TwilightForest.Add(FName(TEXT("boss_volgan")), FName(TEXT("hangwood_eclipse")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("sub_hw_barrow"))))
		{
			TMap<FName, FName>& RootBarrow = ZoneOverrides.Add(FName(TEXT("sub_hw_barrow")));
			RootBarrow.Add(FName(TEXT("twilight_forest_explore")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("twilight_forest_combat")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("twilight_forest_boss")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("sub_hw_barrow_explore")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("sub_hw_barrow_combat")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("forest_explore")), FName(TEXT("hangwood_eclipse")));
			RootBarrow.Add(FName(TEXT("forest_combat")), FName(TEXT("hangwood_eclipse")));
		}
		// M4.1: Ensure Ch3-5 & sub-dungeons always route through real 4-stem adaptive scores (zero silent chapters).
		if (!ZoneOverrides.Contains(FName(TEXT("anvil_mountains"))))
		{
			TMap<FName, FName>& Anvil = ZoneOverrides.Add(FName(TEXT("anvil_mountains")));
			Anvil.Add(FName(TEXT("anvil_mountains_explore")), FName(TEXT("labyrinth_combat")));
			Anvil.Add(FName(TEXT("anvil_mountains_combat")), FName(TEXT("labyrinth_combat")));
			Anvil.Add(FName(TEXT("anvil_mountains_victory")), FName(TEXT("valdras_falls")));
			Anvil.Add(FName(TEXT("mountain_explore")), FName(TEXT("labyrinth_combat")));
			Anvil.Add(FName(TEXT("mountain_combat")), FName(TEXT("labyrinth_combat")));
			Anvil.Add(FName(TEXT("mountain_victory")), FName(TEXT("valdras_falls")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("sub_dwarf_mine"))))
		{
			TMap<FName, FName>& Mine = ZoneOverrides.Add(FName(TEXT("sub_dwarf_mine")));
			Mine.Add(FName(TEXT("anvil_mountains_explore")), FName(TEXT("labyrinth_combat")));
			Mine.Add(FName(TEXT("anvil_mountains_combat")), FName(TEXT("labyrinth_combat")));
			Mine.Add(FName(TEXT("sub_dwarf_mine_explore")), FName(TEXT("labyrinth_combat")));
			Mine.Add(FName(TEXT("sub_dwarf_mine_combat")), FName(TEXT("labyrinth_combat")));
			Mine.Add(FName(TEXT("mountain_explore")), FName(TEXT("labyrinth_combat")));
			Mine.Add(FName(TEXT("mountain_combat")), FName(TEXT("labyrinth_combat")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("scorching_desert"))))
		{
			TMap<FName, FName>& Desert = ZoneOverrides.Add(FName(TEXT("scorching_desert")));
			Desert.Add(FName(TEXT("scorching_desert_explore")), FName(TEXT("red_field")));
			Desert.Add(FName(TEXT("scorching_desert_combat")), FName(TEXT("siege")));
			Desert.Add(FName(TEXT("scorching_desert_victory")), FName(TEXT("valdras_falls")));
			Desert.Add(FName(TEXT("desert_explore")), FName(TEXT("red_field")));
			Desert.Add(FName(TEXT("desert_combat")), FName(TEXT("siege")));
			Desert.Add(FName(TEXT("desert_victory")), FName(TEXT("valdras_falls")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("abyss_rift"))))
		{
			TMap<FName, FName>& Rift = ZoneOverrides.Add(FName(TEXT("abyss_rift")));
			Rift.Add(FName(TEXT("abyss_rift_explore")), FName(TEXT("abyss_rift_explore")));
			Rift.Add(FName(TEXT("abyss_rift_combat")), FName(TEXT("labyrinth_combat")));
			Rift.Add(FName(TEXT("abyss_rift_victory")), FName(TEXT("valdras_falls")));
			Rift.Add(FName(TEXT("abyss_explore")), FName(TEXT("abyss_rift_explore")));
			Rift.Add(FName(TEXT("abyss_combat")), FName(TEXT("labyrinth_combat")));
			Rift.Add(FName(TEXT("abyss_victory")), FName(TEXT("valdras_falls")));
		}
		if (!ZoneOverrides.Contains(FName(TEXT("sub_demon_altar"))))
		{
			TMap<FName, FName>& Altar = ZoneOverrides.Add(FName(TEXT("sub_demon_altar")));
			Altar.Add(FName(TEXT("abyss_rift_explore")), FName(TEXT("labyrinth_combat")));
			Altar.Add(FName(TEXT("abyss_rift_combat")), FName(TEXT("labyrinth_combat")));
			Altar.Add(FName(TEXT("sub_demon_altar_explore")), FName(TEXT("labyrinth_combat")));
			Altar.Add(FName(TEXT("sub_demon_altar_combat")), FName(TEXT("labyrinth_combat")));
			Altar.Add(FName(TEXT("abyss_explore")), FName(TEXT("labyrinth_combat")));
			Altar.Add(FName(TEXT("abyss_combat")), FName(TEXT("labyrinth_combat")));
		}
	}

	// ---- stingers ----
	const abyss::JsonValue& S = Root.Get("stingers");
	if (S.IsObject())
	{
		Stingers.ChapterCardByMood.Reset();
		for (const abyss::JsonMember& Mood : S.Get("chapterCard").Members())
		{
			Stingers.ChapterCardByMood.Add(FName(AbyssText::ToFString(Mood.key)), JsonName(Mood.value));
		}
		Stingers.ChapterCardFallback = JsonName(S.Get("chapterCardFallback"));
		Stingers.BossIntro = JsonName(S.Get("bossIntro"));
		Stingers.Whisper = JsonName(S.Get("whisper"));
		Stingers.CutsceneIn = JsonName(S.Get("cutsceneIn"));
		const abyss::JsonValue& Duck = S.Get("duck");
		ReadDuck(Duck.Get("chapterCard"), Stingers.ChapterCardDuck);
		ReadDuck(Duck.Get("bossIntro"), Stingers.BossIntroDuck);
		ReadDuck(Duck.Get("whisper"), Stingers.WhisperDuck);
		Stingers.WhisperFadeSec = JsonFloat(S.Get("whisperFadeSec"), Stingers.WhisperFadeSec);
		Stingers.ChapterCardFadeOutSec = JsonFloat(S.Get("chapterCardFadeOutSec"), Stingers.ChapterCardFadeOutSec);
		Stingers.BossIntroFadeOutSec = JsonFloat(S.Get("bossIntroFadeOutSec"), Stingers.BossIntroFadeOutSec);
	}

	// ---- ambience ----
	const abyss::JsonValue& Amb = Root.Get("ambience");
	if (Amb.IsObject())
	{
		Ambience.ByTheme.Reset();
		Ambience.ByZone.Reset();
		for (const abyss::JsonMember& Theme : Amb.Get("themes").Members())
		{
			Ambience.ByTheme.Add(FName(AbyssText::ToFString(Theme.key)), JsonName(Theme.value));
		}
		for (const abyss::JsonMember& Zone : Amb.Get("zones").Members())
		{
			Ambience.ByZone.Add(FName(AbyssText::ToFString(Zone.key)), JsonName(Zone.value));
		}
		Ambience.FadeInSec = JsonFloat(Amb.Get("fadeInSec"), Ambience.FadeInSec);
		Ambience.FadeOutSec = JsonFloat(Amb.Get("fadeOutSec"), Ambience.FadeOutSec);
		Ambience.Gain = FMath::Max(0.f, JsonFloat(Amb.Get("gain"), Ambience.Gain));
		Ambience.CinematicDuckDb = JsonFloat(Amb.Get("duckInCinematicDb"), Ambience.CinematicDuckDb);

		// M4.1: Populate ambience beds for Ch2-5 & subterranean zones (sculpted per-biome via pitch + LPF in AbyssAudioSystem).
		auto EnsureThemeBed = [&](const TCHAR* Theme, const TCHAR* Asset)
		{
			const FName Key(Theme);
			if (!Ambience.ByTheme.Contains(Key))
			{
				Ambience.ByTheme.Add(Key, FName(Asset));
			}
		};
		auto EnsureZoneBed = [&](const TCHAR* Zone, const TCHAR* Asset)
		{
			const FName Key(Zone);
			if (!Ambience.ByZone.Contains(Key))
			{
				Ambience.ByZone.Add(Key, FName(Asset));
			}
		};
		EnsureThemeBed(TEXT("forest"), TEXT("SW_AMB_March"));
		EnsureThemeBed(TEXT("hangwood"), TEXT("SW_AMB_March"));
		EnsureThemeBed(TEXT("mountain"), TEXT("SW_AMB_March"));
		EnsureThemeBed(TEXT("desert"), TEXT("SW_AMB_Plains"));
		EnsureThemeBed(TEXT("abyss"), TEXT("SW_AMB_BreachRim"));
		EnsureThemeBed(TEXT("labyrinth"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("twilight_forest"), TEXT("SW_AMB_March"));
		EnsureZoneBed(TEXT("anvil_mountains"), TEXT("SW_AMB_March"));
		EnsureZoneBed(TEXT("scorching_desert"), TEXT("SW_AMB_Plains"));
		EnsureZoneBed(TEXT("abyss_rift"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("sub_rf_pit"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("sub_hw_barrow"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("sub_dwarf_mine"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("sub_demon_altar"), TEXT("SW_AMB_BreachRim"));
		EnsureZoneBed(TEXT("abyss_labyrinth"), TEXT("SW_AMB_BreachRim"));
	}

	// ---- footsteps ----
	const abyss::JsonValue& Fs = Root.Get("footsteps");
	if (Fs.IsObject())
	{
		Footsteps.Surfaces.Reset();
		for (const abyss::JsonMember& Surface : Fs.Get("surfaces").Members())
		{
			Footsteps.Surfaces.Add(FName(AbyssText::ToFString(Surface.key)), JsonNames(Surface.value));
		}
		if (Fs.Get("tileSurface").IsObject())
		{
			Footsteps.TileSurface.Reset();
			for (const abyss::JsonMember& Tile : Fs.Get("tileSurface").Members())
			{
				Footsteps.TileSurface.Add(FName(AbyssText::ToFString(Tile.key)), JsonName(Tile.value));
			}
		}
		if (Fs.Has("notifies"))
		{
			Footsteps.Notifies = JsonNames(Fs.Get("notifies"));
		}
		Footsteps.FallbackStrideCm = FMath::Max(10.f, JsonFloat(Fs.Get("fallbackStrideCm"), Footsteps.FallbackStrideCm));
		Footsteps.NotifyTimeoutSec = FMath::Max(0.1f, JsonFloat(Fs.Get("notifyTimeoutSec"), Footsteps.NotifyTimeoutSec));
		Footsteps.MinIntervalSec = FMath::Max(0.f, JsonFloat(Fs.Get("minIntervalSec"), Footsteps.MinIntervalSec));
		Footsteps.Gain = FMath::Max(0.f, JsonFloat(Fs.Get("gain"), Footsteps.Gain));
	}

	// ---- jukebox (audio.md 8.3) ----
	const abyss::JsonValue& Jb = Root.Get("jukebox");
	if (Jb.IsObject())
	{
		if (Jb.Has("tracks"))
		{
			Jukebox.Tracks.Reset();
			for (const abyss::JsonValue& Row : Jb.Get("tracks").Items())
			{
				FAbyssJukeboxEntry Entry;
				Entry.TitleKey = AbyssText::ToFString(Row.Get("titleKey").AsString());
				Entry.Track = JsonName(Row.Get("track"));
				if (!Entry.Track.IsNone())
				{
					Jukebox.Tracks.Add(MoveTemp(Entry));
				}
			}
		}
		Jukebox.FadeOutSec = FMath::Max(0.f, JsonFloat(Jb.Get("fadeOutSec"), Jukebox.FadeOutSec));
		Jukebox.FadeInSec = FMath::Max(0.f, JsonFloat(Jb.Get("fadeInSec"), Jukebox.FadeInSec));
	}

	// ---- spatial (A4) ----
	const abyss::JsonValue& Sp = Root.Get("spatial");
	if (Sp.IsObject())
	{
		Spatial.Spread = FMath::Clamp(JsonFloat(Sp.Get("spread"), Spatial.Spread), 0.f, 1.f);
		Spatial.HalfWidthCm = FMath::Max(1.f, JsonFloat(Sp.Get("halfWidthCm"), Spatial.HalfWidthCm));
		Spatial.VirtualDistanceCm = FMath::Max(1.f, JsonFloat(Sp.Get("virtualDistanceCm"), Spatial.VirtualDistanceCm));
	}

	// ---- dark remake (U7): kept as JSON for the rule helpers ----
	VoiceFamiliesJson = Root.Get("voiceFamilies");
	MusicDirectorJson = Root.Get("musicDirector");
	AmbienceJson = Root.Get("ambience");
	CueTriggersJson = Root.Get("cueTriggers");

	const abyss::JsonValue& Defaults = Root.Get("defaults");
	DefaultMusicVolume = JsonFloat(Defaults.Get("musicVolume"), DefaultMusicVolume);
	DefaultSfxVolume = JsonFloat(Defaults.Get("sfxVolume"), DefaultSfxVolume);

	(void)CoreCues;
	bFromFile = true;
	return true;
}

const FAbyssAudioAssetDef* FAbyssAudioManifest::FindAsset(FName Name) const
{
	return Assets.Find(Name);
}

FAbyssAudioAssetDef FAbyssAudioManifest::ResolveAsset(FName Name, const TCHAR* FallbackFolder) const
{
	if (const FAbyssAudioAssetDef* Found = Assets.Find(Name))
	{
		return *Found;
	}
	FAbyssAudioAssetDef Def;
	Def.Name = Name;
	Def.Path = MakeAssetPath(FallbackFolder, Name);
	return Def;
}

const FAbyssAudioCueDef* FAbyssAudioManifest::FindCue(FName CueId) const
{
	return Cues.Find(CueId);
}

const FAbyssMusicTrackDef* FAbyssAudioManifest::FindTrack(FName TrackKey) const
{
	return Tracks.Find(TrackKey);
}

FName FAbyssAudioManifest::ApplyZoneOverride(FName ZoneId, FName TrackKey) const
{
	if (const TMap<FName, FName>* Table = ZoneOverrides.Find(ZoneId))
	{
		if (const FName* To = Table->Find(TrackKey))
		{
			return *To;
		}
	}
	return TrackKey;
}

FAbyssMusicTrackDef FAbyssAudioManifest::ResolveTrack(FName TrackKey) const
{
	if (const FAbyssMusicTrackDef* Found = Tracks.Find(TrackKey))
	{
		return *Found;
	}
	FAbyssMusicTrackDef Track;
	Track.Key = TrackKey;
	Track.Asset = ConventionalMusicAsset(TrackKey);
	return Track;
}
