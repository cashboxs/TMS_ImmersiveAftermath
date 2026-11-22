Scriptname TMS_ImmersiveAftermathQuest extends Quest


Bool Property bNotify = False Auto
Bool Property bDebug = False Auto

Bool Property bEnableRomanceBranch = True Auto
Bool Property bEnableSleepBranch = True Auto
Bool Property bUseAISleepBed = False Auto
Bool Property bEnableBathBranch = True Auto

Bool Property EnableDefeatBridgeSoftBlock = True Auto
String Property DefeatBridgePluginName = "TMS_DefeatBridge.esp" Auto
Int Property DefeatBridgeRunningGVFormID = 0x801 Auto

Bool Property EnablePlayerAnimatedRedress = True Auto

Float Property RedressDelayOnEnd = 0.0 Auto
Float Property BedSceneFadeDelay = 0.0 Auto
Float Property BedExitRedressDelay = 0.5 Auto
Float Property BedMaxDistanceForBedScene = 200.0 Auto

Float Property fBathCheckInterval = 0.5 Auto
Float Property fBathWaterRadius = 500.0 Auto
Int   Property iBathPendingMaxChecks = 60 Auto

String Property BedExitEventName = "idleBedGetUp" Auto

Idle Property TMS_BedProneIdle Auto
Spell Property TMS_BathStateSpell Auto

FormList Property TMS_ExtraClothingList Auto
Form Property storedLeftHandSpell Auto Hidden
Form Property storedRightHandSpell Auto Hidden
ReferenceAlias Property TMS_AfterSceneBedAlias Auto
ObjectReference[] Property BathWaterMarkers Auto


String Property ATJPluginFileName = "TMS_FollowerAskToJoin.esp" Auto
Int Property ATJJoinActiveGVFormID = 0x000D66 Auto
Int Property ATJJoinUntilGVFormID = 0x000D67 Auto

String Property DBPluginFileName = "TMS_DefeatBridge.esp" Auto
Int Property DBEventRunningGVFormID = 0x001801 Auto

String Property FSPluginFileName = "GenericFollowerSex.esp" Auto
Int Property FSAddonMiniActiveGVFormID = 0x000D8B Auto
Int Property FSAddonMiniUntilGVFormID = 0x000D8D Auto


Bool bIMSceneAccepted = False
Int iIMSceneThread = -1
Int iBathAnimationMode = 1
Bool bBathAnimationStarted = False
Bool bBathCancelRequested = False

Bool bBathBranchActive = False
Bool bBathPending = False
Int  iBathPendingCount = 0

Bool bSceneHasSleepableBed = False
ObjectReference sceneBedRef = None
Bool bWaitingBedExit = False

Bool bPlayerAISleepActive = False
Bool bPlayerAISleepRunning = False

Bool bSnapshotValid = False
Armor storedBody
Armor storedHands
Armor storedFeet
Armor storedHead


Function TMS_SyncRuntimeSettings()
	bEnableSleepBranch = TMS_IANativeUtils.GetEnableSleepBranch()
	iBathAnimationMode = TMS_IANativeUtils.GetBathAnimationMode()
	bUseAISleepBed = TMS_IANativeUtils.GetUseAISleepBed()
	EnablePlayerAnimatedRedress = TMS_IANativeUtils.GetEnableAnimatedRedress()
	bEnableBathBranch = TMS_IANativeUtils.GetEnableBathBranch()
	bDebug = TMS_IANativeUtils.GetDebugLogging()

	Float pendingWindow = TMS_IANativeUtils.GetBathPendingWindowSeconds()

	If fBathCheckInterval <= 0.0
		fBathCheckInterval = 0.5
	EndIf

	iBathPendingMaxChecks = Math.Ceiling(pendingWindow / fBathCheckInterval)
	If iBathPendingMaxChecks < 1
		iBathPendingMaxChecks = 1
	EndIf
EndFunction


Event OnInit()
	TMS_RegisterAll()
EndEvent

Event OnPlayerLoadGame()
	TMS_RegisterAll()
EndEvent

Function TMS_RegisterAll()
	TMS_SyncRuntimeSettings()
    UnregisterForAllModEvents()

	RegisterForModEvent("ostim_start", "OnOStimStart")
	RegisterForModEvent("ostim_end", "OnOStimEnd")
	RegisterForModEvent("TMS_IM_RestoreControl", "OnIMRestoreControl")

	bWaitingBedExit = False
	bIMSceneAccepted = False
	iIMSceneThread = -1

	bBathCancelRequested = True
EndFunction

Function OnIMRestoreControl(String eventName, String strArg, Float numArg, Form sender)
	bBathCancelRequested = True
	StopPlayerAISleep(False)
	Debug.Notification("Player control restored")
	L("OnIMRestoreControl: player control restore requested from SKSEMF.")
EndFunction


Function L(String s)
	If bDebug
		Debug.Trace("[TMS AFTERMATH] " + s, 0)
	EndIf
EndFunction

Function LogNotify(String msg)
	If bNotify
		Debug.Notification("[Aftermath] " + msg)
	EndIf
EndFunction

String Function ResolveATJPluginFileName()
	If ATJPluginFileName != "" && Game.GetModByName(ATJPluginFileName) != 255
		Return ATJPluginFileName
	EndIf

	Return ""
EndFunction

Bool Function IsATJJoinActive()
	String pluginName = ResolveATJPluginFileName()
	If pluginName == ""
		Return False
	EndIf

	GlobalVariable activeGV = Game.GetFormFromFile(ATJJoinActiveGVFormID, pluginName) as GlobalVariable
	If !activeGV || activeGV.GetValueInt() != 1
		Return False
	EndIf

	GlobalVariable untilGV = Game.GetFormFromFile(ATJJoinUntilGVFormID, pluginName) as GlobalVariable
	If !untilGV
		Return True
	EndIf

	Float untilTime = untilGV.GetValue()
	If untilTime <= 0.0 || Utility.GetCurrentRealTime() <= untilTime
		Return True
	EndIf

	Return False
EndFunction

Bool Function IsDBEventRunning()
	If DBPluginFileName == "" || Game.GetModByName(DBPluginFileName) == 255
		Return False
	EndIf

	GlobalVariable runningGV = Game.GetFormFromFile(DBEventRunningGVFormID, DBPluginFileName) as GlobalVariable
	If runningGV && runningGV.GetValueInt() == 1
		Return True
	EndIf

	Return False
EndFunction

Bool Function IsFSAddonMiniActive()
	If FSPluginFileName == "" || Game.GetModByName(FSPluginFileName) == 255
		Return False
	EndIf

	GlobalVariable activeGV = Game.GetFormFromFile(FSAddonMiniActiveGVFormID, FSPluginFileName) as GlobalVariable
	If !activeGV || activeGV.GetValueInt() != 1
		Return False
	EndIf

	GlobalVariable untilGV = Game.GetFormFromFile(FSAddonMiniUntilGVFormID, FSPluginFileName) as GlobalVariable
	If !untilGV
		Return True
	EndIf

	Float untilTime = untilGV.GetValue()
	If untilTime <= 0.0 || Utility.GetCurrentRealTime() <= untilTime
		Return True
	EndIf

	Return False
EndFunction

String Function GetProtectedOStimSkipReason()
	If IsATJJoinActive()
		Return "ATJ join transition active"
	EndIf

	If IsDBEventRunning()
		Return "DefeatBridge event running"
	EndIf

	If IsFSAddonMiniActive()
		Return "FS addon mini active"
	EndIf

	Return ""
EndFunction

Function ClearOStimSceneStateForSoftSkip(String reason)
	sceneBedRef = None
	bSceneHasSleepableBed = False
	bWaitingBedExit = False
	L("Soft compatibility skip: cleared pending IM scene state. reason=" + reason)
EndFunction

Function ClearOStimSceneStateForATJSkip(String reason)
	ClearOStimSceneStateForSoftSkip(reason)
EndFunction


Function OnOStimStart(String eventName, String strArg, Float numArg, Form sender)
	TMS_SyncRuntimeSettings()
	Int tid = numArg as Int
	If tid != 0
		Return
	EndIf


	bIMSceneAccepted = False
	iIMSceneThread = -1
	If !TMS_IANativeUtils.GetEnableIM()
		L("OnOStimStart: IM disabled; ignoring this player scene")
		Return
	EndIf

	If IsATJJoinActive()
		ClearOStimSceneStateForSoftSkip("OnOStimStart: ATJ join transition active")
		L("OnOStimStart skipped: ATJ join transition active")
		Return
	EndIf

	If IsFSAddonMiniActive()
		ClearOStimSceneStateForSoftSkip("OnOStimStart: FS addon mini active")
		L("OnOStimStart skipped: FS addon mini active")
		Return
	EndIf

	Actor playerRef = Game.GetPlayer()
	If playerRef == None
		Return
	EndIf

	bIMSceneAccepted = True
	iIMSceneThread = tid
	SnapshotPlayerEquipment(playerRef)
	TMS_SnapshotHandSpells(playerRef)
	TMS_RecordExtraEquipment(playerRef)

	sceneBedRef = None
	bSceneHasSleepableBed = False
	bWaitingBedExit = False

	If bEnableSleepBranch
		ObjectReference bedRef = None
		String furnType = ""

		Utility.Wait(0.2)
		bedRef = othread.GetFurniture(tid)
		furnType = othread.GetFurnitureType(tid)

		If bedRef == None || furnType == ""
			Utility.Wait(0.2)
			bedRef = othread.GetFurniture(tid)
			furnType = othread.GetFurnitureType(tid)
		EndIf

		If bedRef != None && furnType == "bed"
			sceneBedRef = bedRef
			bSceneHasSleepableBed = True
			L("OnOStimStart: captured OStim bed furniture -> " + (bedRef as String) + " type=" + furnType)
		Else
			L("OnOStimStart: no bed furniture captured. bedRef=" + (bedRef as String) + " type=" + furnType)
		EndIf
	EndIf

	L("OnOStimStart: equipment snapshot stored.")
EndFunction

Function OnOStimEnd(String eventName, String strArg, Float numArg, Form sender)
	Int tid = numArg as Int


	L("OnOStimEnd received: tid=" + tid + " accepted=" + bIMSceneAccepted + " storedTid=" + iIMSceneThread)
	If !bIMSceneAccepted || iIMSceneThread != 0 || (tid != -1 && tid != 0)
		L("OnOStimEnd rejected: no accepted player scene or unexpected end value")
		Return
	EndIf

	bIMSceneAccepted = False
	iIMSceneThread = -1
	TMS_SyncRuntimeSettings()
	Actor playerRef = Game.GetPlayer()
	If playerRef == None
		Return
	EndIf

	If IsDefeatBridgeEventRunning()
		L("OnOStimEnd: skipped because DefeatBridge event is running.")

		sceneBedRef = None
		bSceneHasSleepableBed = False
		bWaitingBedExit = False

		Return
	EndIf

	If IsATJJoinActive()
		ClearOStimSceneStateForSoftSkip("OnOStimEnd: ATJ join transition active")
		L("OnOStimEnd skipped: ATJ join transition active")
		Return
	EndIf

	If IsFSAddonMiniActive()
		ClearOStimSceneStateForSoftSkip("OnOStimEnd: FS addon mini active")
		L("OnOStimEnd skipped: FS addon mini active")
		Return
	EndIf

	L("OnOStimEnd: tid=" + tid)

	ObjectReference nativeMoveTarget = None

	If (bEnableSleepBranch as Bool) && (bSceneHasSleepableBed as Bool) && sceneBedRef != None
		If !(bUseAISleepBed as Bool)
			nativeMoveTarget = sceneBedRef
			L("OnOStimEnd: native post-end window will pre-move player to bed.")
		Else
			L("OnOStimEnd: native post-end window: AI sleep branch, no native move.")
		EndIf
	Else
		L("OnOStimEnd: native post-end window: no move target.")
	EndIf

	L("OnOStimEnd: calling native post-end window.")
	TMS_IANativeUtils.BeginPostEndReStrip(playerRef, 1.0, nativeMoveTarget)

	Bool wantsBath = bEnableBathBranch && !playerRef.IsInCombat() && TMS_HasNearbyBathWater(playerRef)
	If wantsBath
		If TMS_TryScheduleBath(playerRef)
			L("OnOStimEnd: bath branch pending, skipping sleep/romance branches.")
			sceneBedRef = None
			bSceneHasSleepableBed = False
			bWaitingBedExit = False
			Return
		EndIf
	EndIf

	If bEnableSleepBranch && bSceneHasSleepableBed && sceneBedRef != None
		L("OnOStimEnd: romantic bed scene, handling sleep branch")

		If BedSceneFadeDelay > 0.0
			Utility.Wait(BedSceneFadeDelay)
		EndIf

		If bUseAISleepBed
			L("OnOStimEnd: sleep branch -> AI bed sleep")
			StartPlayerAISleep(playerRef, sceneBedRef)
		Else
			L("OnOStimEnd: sleep branch -> direct bed prone idle")
			TMS_PlayBedProneIdle(playerRef, sceneBedRef)
		EndIf

		sceneBedRef = None
		bSceneHasSleepableBed = False

		If EnablePlayerAnimatedRedress && BedExitEventName != ""
			bWaitingBedExit = True
			RegisterForAnimationEvent(playerRef as ObjectReference, BedExitEventName)
			L("Registered for bed exit animation event: " + BedExitEventName)
		Else
			bWaitingBedExit = False
			L("Bed exit event name empty or redress disabled, skip animation event registration.")
		EndIf

		Return
	EndIf

	sceneBedRef = None
	bSceneHasSleepableBed = False
	bWaitingBedExit = False

	If !EnablePlayerAnimatedRedress || !bEnableRomanceBranch
		Return
	EndIf

	L("OnOStimEnd: romantic branch, starting player redress sequence.")
	If RedressDelayOnEnd > 0.0
		Utility.Wait(RedressDelayOnEnd)
	EndIf

	StartPlayerAnimatedRedress(playerRef)
EndFunction


Event OnAnimationEvent(ObjectReference akSource, String akEventName)
	Actor playerRef = Game.GetPlayer()

	If akSource != playerRef as ObjectReference
		Return
	EndIf

	If bPlayerAISleepActive && akEventName == "IdleBedEnterToSleep"
		L("AISleep: enter sleep detected")
		StopPlayerAISleep(True)
		Return
	EndIf

	If !bWaitingBedExit
		Return
	EndIf

	If akEventName != BedExitEventName
		Return
	EndIf

	L("OnAnimationEvent: bed exit event received, waiting " + (BedExitRedressDelay as String))
	bWaitingBedExit = False
	UnregisterForAnimationEvent(playerRef as ObjectReference, BedExitEventName)

	If EnablePlayerAnimatedRedress
		Utility.Wait(BedExitRedressDelay)
		StartPlayerAnimatedRedress(playerRef)
	EndIf
EndEvent


Function StartPlayerAISleep(Actor playerRef, ObjectReference bedRef)
	If playerRef == None || bedRef == None
		L("StartPlayerAISleep: playerRef or bedRef is None")
		Return
	EndIf

	If bPlayerAISleepRunning
		L("StartPlayerAISleep: already running")
		Return
	EndIf

	bPlayerAISleepRunning = True
	bPlayerAISleepActive = True

	If TMS_AfterSceneBedAlias != None
		TMS_AfterSceneBedAlias.ForceRefTo(bedRef)
		L("StartPlayerAISleep: bed alias forced to " + (bedRef as String))
	Else
		L("StartPlayerAISleep: TMS_AfterSceneBedAlias is None")
	EndIf

	Debug.SendAnimationEvent(playerRef as ObjectReference, "IdleForceDefaultState")
	Game.ForceThirdPerson()
	Game.DisablePlayerControls(True, True, True, False, True, False, True, True, 0)

	Utility.Wait(0.2)

	playerRef.EvaluatePackage()
	Game.SetPlayerAIDriven(True)

	UnregisterForAnimationEvent(playerRef as ObjectReference, "IdleBedEnterToSleep")
	RegisterForAnimationEvent(playerRef as ObjectReference, "IdleBedEnterToSleep")

	L("StartPlayerAISleep: AI driven enabled, waiting for package to move player to bed")
	L("Registered for AI sleep enter animation event: IdleBedEnterToSleep")
EndFunction

Function StopPlayerAISleep(Bool bSuccess)
	Actor playerRef = Game.GetPlayer()

	L("StopPlayerAISleep: begin, success=" + (bSuccess as String))

	Game.SetPlayerAIDriven(False)
	Game.EnablePlayerControls(True, True, True, True, True, True, True, True, 0)

	If playerRef != None
		playerRef.EvaluatePackage()
		UnregisterForAnimationEvent(playerRef as ObjectReference, "IdleBedEnterToSleep")
	EndIf

	bPlayerAISleepActive = False
	bPlayerAISleepRunning = False

	If TMS_AfterSceneBedAlias != None
		TMS_AfterSceneBedAlias.Clear()
	EndIf

	If bSuccess
		L("StopPlayerAISleep: success")
	Else
		L("StopPlayerAISleep: failed -> fallback")
	EndIf
EndFunction

Function TMS_PlayBedProneIdle(Actor akActor, ObjectReference bedRef)
	If akActor == None || bedRef == None
		Return
	EndIf

	akActor.StopCombat()
	akActor.StopCombatAlarm()
	akActor.InterruptCast()

	L("TMS_PlayBedProneIdle: native move already handled, playing bed prone idle on bed " + (bedRef as String))



	If TMS_BedProneIdle
		akActor.PlayIdle(TMS_BedProneIdle)
		L("TMS_PlayBedProneIdle: PlayIdle invoked.")
	Else
		L("TMS_PlayBedProneIdle: TMS_BedProneIdle is None.")
	EndIf
EndFunction


Bool Function TMS_HasNearbyBathWater(Actor akActor)
	If akActor == None
		Return False
	EndIf

	If po3_sksefunctions.IsActorInWater(akActor)
		L("BathCheck: IsActorInWater -> true")
		Return True
	EndIf

	If akActor.IsSwimming()
		L("BathCheck: IsSwimming -> true")
		Return True
	EndIf

	Cell parentCell = akActor.GetParentCell()
	If parentCell == None
		L("BathCheck: no parent cell -> false")
		Return False
	EndIf

	Float waterHeight = parentCell.GetWaterLevel()
	If waterHeight <= -100000.0
		L("BathCheck: cell has no water -> false")
		Return False
	EndIf

	Float dz = akActor.GetPositionZ() - waterHeight
	L("BathCheck: not in water (dz=" + (dz as String) + ") -> false")
	Return False
EndFunction

Bool Function TMS_TryScheduleBath(Actor akActor)
	TMS_SyncRuntimeSettings()
	If !bEnableBathBranch
		Return False
	EndIf
	If akActor == None
		Return False
	EndIf


	If akActor.GetActorBase().GetSex() != 1
		L("TMS_TryScheduleBath: no Malignis animation for this actor, skip bath.")
		Return False
	EndIf
	If akActor.IsInCombat()
		L("TMS_TryScheduleBath: actor in combat, abort.")
		Return False
	EndIf


	akActor.QueueNiNodeUpdate()

	bBathPending = True
	iBathPendingCount = 0
	L("TMS_TryScheduleBath: bath pending started for " + (akActor as String))
	RegisterForSingleUpdate(fBathCheckInterval)
	Return True
EndFunction



String Function TMS_GetMalignisEvent(Int aiMode)
	If aiMode == 1
		Return "mzinBatheA5_T1"
	ElseIf aiMode == 2
		Return "mzinBatheA5_T2"
	ElseIf aiMode == 3
		Return "mzinBatheA5_T3"
	ElseIf aiMode == 4
		Return "mzinBatheA5_T4"
	EndIf
	Return ""
EndFunction

Float Function TMS_GetMalignisDuration(Int aiMode)
	If aiMode == 1
		Return 10.70
	ElseIf aiMode == 2
		Return 25.00
	ElseIf aiMode == 3
		Return 39.40
	ElseIf aiMode == 4
		Return 64.20
	EndIf

	Return 10.70
EndFunction

Function TMS_StopBathAnimation(Actor akActor)
	If bBathAnimationStarted && akActor != None

		Debug.SendAnimationEvent(akActor, "IdleForceDefaultState")
	EndIf
	bBathAnimationStarted = False
EndFunction

Function TMS_EndBathBranchSimple(Actor akActor, Bool abRedress)
	TMS_IANativeUtils.StopBathDialogue()
	TMS_StopBathAnimation(akActor)
	If akActor != None && TMS_BathStateSpell != None
		akActor.RemoveSpell(TMS_BathStateSpell)
	EndIf

	bBathPending = False
	iBathPendingCount = 0
	bBathBranchActive = False

	If abRedress && akActor != None
		SendBSCleanupAllSilent()
		StartPlayerAnimatedRedress(akActor)
	EndIf
EndFunction

Function TMS_StartBathBranchSimple(Actor akActor)
	TMS_SyncRuntimeSettings()
	If !bEnableBathBranch
		Return
	EndIf
	If akActor == None
		Return
	EndIf
	If TMS_BathStateSpell == None
		L("TMS_StartBathBranchSimple: TMS_BathStateSpell is None, abort.")
		Return
	EndIf
	If bBathBranchActive
		L("TMS_StartBathBranchSimple: bath already active, skip.")
		Return
	EndIf

	bBathBranchActive = True
	bBathCancelRequested = False
	bBathAnimationStarted = False

	Int currentBathMode = iBathAnimationMode
	bBathPending = False
	iBathPendingCount = 0

	L("TMS_StartBathBranchSimple: starting bath for " + (akActor as String))



	If akActor.GetActorBase().GetSex() != 1
		L("TMS_StartBathBranchSimple: actor has no supported Malignis bath animation")
		bBathBranchActive = False
		Return
	EndIf
	String bathEvent = TMS_GetMalignisEvent(currentBathMode)
	If bathEvent == ""
		L("TMS_StartBathBranchSimple: invalid Malignis mode, abort")
		bBathBranchActive = False
		Return
	EndIf
	L("TMS_StartBathBranchSimple: sending Malignis event " + bathEvent)
	Debug.SendAnimationEvent(akActor, bathEvent)
	bBathAnimationStarted = True

	akActor.AddSpell(TMS_BathStateSpell, False)
	L("TMS_StartBathBranchSimple: bath state spell added.")

	If akActor == Game.GetPlayer()
		If TMS_IANativeUtils.PlayBathDialogue(akActor)
			L("TMS_StartBathBranchSimple: bath dialogue started.")
		Else
			L("TMS_StartBathBranchSimple: bath dialogue unavailable or disabled.")
		EndIf
	EndIf

	Float fRemain = TMS_GetMalignisDuration(currentBathMode)
	L("TMS_StartBathBranchSimple: target duration=" + (fRemain as String))
	While fRemain > 0.0
		Float step = 0.25
		If fRemain < step
			step = fRemain
		EndIf
		Utility.Wait(step)
		fRemain -= step

		If bBathCancelRequested || !bBathBranchActive
			L("TMS_StartBathBranchSimple: cancelled")
			TMS_EndBathBranchSimple(akActor, False)
			Return
		EndIf

		If akActor.IsInCombat()
			L("TMS_StartBathBranchSimple: interrupted - actor entered combat.")
			TMS_EndBathBranchSimple(akActor, False)
			Return
		EndIf

		If !po3_sksefunctions.IsActorInWater(akActor)
			L("TMS_StartBathBranchSimple: interrupted - actor left water.")
			TMS_EndBathBranchSimple(akActor, False)
			Return
		EndIf
	EndWhile


	If bBathAnimationStarted
		Utility.Wait(0.05)
		If bBathCancelRequested || akActor.IsInCombat() || !po3_sksefunctions.IsActorInWater(akActor)
			TMS_EndBathBranchSimple(akActor, False)
			Return
		EndIf
	EndIf
	L("TMS_StartBathBranchSimple: bath finished normally, starting redress.")
	TMS_EndBathBranchSimple(akActor, True)
	L("TMS_StartBathBranchSimple: bath branch finished cleanly.")
EndFunction


Function SnapshotPlayerEquipment(Actor akActor)
	If akActor == None
		Return
	EndIf

	storedHands = akActor.GetWornForm(8) as Armor
	storedFeet  = akActor.GetWornForm(128) as Armor
	storedHead  = akActor.GetWornForm(1) as Armor
	storedBody  = akActor.GetWornForm(4) as Armor

	bSnapshotValid = storedHands != None || storedFeet != None || storedHead != None || storedBody != None

	If bSnapshotValid
		L("SnapshotPlayerEquipment: snapshot stored (body/hands/feet/head).")
	Else
		L("SnapshotPlayerEquipment: no core armor equipped, snapshot is empty.")
	EndIf
EndFunction

Function TMS_RecordExtraEquipment(Actor akActor)
	If akActor == None
		Return
	EndIf
	If TMS_ExtraClothingList == None
		L("TMS_RecordExtraEquipment: TMS_ExtraClothingList is none, skip extra snapshot.")
		Return
	EndIf

	TMS_ClearExtraEquipment()

	Form[] equippedForms = po3_sksefunctions.AddAllEquippedItemsToArray(akActor)
	If !equippedForms
		L("TMS_RecordExtraEquipment: equippedForms is none, skip extra snapshot.")
		Return
	EndIf

	Int i = 0
	While i < equippedForms.Length
		Armor piece = equippedForms[i] as Armor
		If piece != None
			Int mask = piece.GetSlotMask()
			If Math.LogicalAnd(mask, 5244928) == 0
				If piece != storedBody && piece != storedFeet && piece != storedHands && piece != storedHead
					TMS_ExtraClothingList.AddForm(piece as Form)
				EndIf
			EndIf
		EndIf
		i += 1
	EndWhile

	Int extraCount = TMS_ExtraClothingList.GetSize()
	L("TMS_RecordExtraEquipment: stored " + (extraCount as String) + " extra armor pieces.")
EndFunction

Function TMS_ClearExtraEquipment()
	If TMS_ExtraClothingList
		TMS_ExtraClothingList.Revert()
	EndIf
EndFunction

Function TMS_RestoreExtraEquipment(Actor akActor)
	If akActor == None
		Return
	EndIf
	If TMS_ExtraClothingList == None
		Return
	EndIf

	Int count = TMS_ExtraClothingList.GetSize()
	If count <= 0
		L("TMS_RestoreExtraEquipment: no extra armor to restore.")
		Return
	EndIf

	Int i = 0
	While i < count
		Armor piece = TMS_ExtraClothingList.GetAt(i) as Armor
		If piece != None
			akActor.EquipItem(piece as Form, False, True)
		EndIf
		i += 1
	EndWhile

	L("TMS_RestoreExtraEquipment: restored " + (count as String) + " extra armor pieces.")
	TMS_ExtraClothingList.Revert()
EndFunction

Function TMS_StripActorKeepSlot50(Actor akActor)
	If akActor == None
		Return
	EndIf

	Armor keepSlot50 = akActor.GetWornForm(1048576) as Armor
	akActor.UnequipAll()

	If keepSlot50 != None
		akActor.EquipItem(keepSlot50 as Form, False, True)
	EndIf
EndFunction

Armor[] Function BuildArmorArray()
	Int count = 0

	If storedBody != None
		count += 1
	EndIf
	If storedFeet != None
		count += 1
	EndIf
	If storedHands != None
		count += 1
	EndIf
	If storedHead != None
		count += 1
	EndIf

	Armor[] arr

	If count == 0
		arr = new Armor[128]
		Return arr
	ElseIf count == 1
		arr = new Armor[1]
	ElseIf count == 2
		arr = new Armor[2]
	ElseIf count == 3
		arr = new Armor[3]
	Else
		arr = new Armor[4]
	EndIf

	Int i = 0

	If storedBody != None
		arr[i] = storedBody
		i += 1
	EndIf

	If storedFeet != None
		arr[i] = storedFeet
		i += 1
	EndIf

	If storedHands != None
		arr[i] = storedHands
		i += 1
	EndIf

	If storedHead != None
		arr[i] = storedHead
		i += 1
	EndIf

	Return arr
EndFunction

Function StartPlayerAnimatedRedress(Actor akActor)
	If akActor == None
		Return
	EndIf

	If storedBody == None && storedFeet == None && storedHands == None && storedHead == None
		L("StartPlayerAnimatedRedress: no core armor snapshot, skip OUndress.")
		akActor.QueueNiNodeUpdate()
		Return
	EndIf

	L("StartPlayerAnimatedRedress: building armor list after native post-end strip.")

	Armor[] armorList = BuildArmorArray()
	Int sex = akActor.GetLeveledActorBase().GetSex()
	Bool isFemale = (sex == 1)

	L("Calling OUndress.AnimateRedress: isFemale=" + (isFemale as String) + ", armorCount=" + (armorList.Length as String))

	Form[] weaponList = new Form[4]
	weaponList[0] = None
	weaponList[1] = None
	weaponList[2] = None
	weaponList[3] = None

	oundress.AnimateRedress(akActor, isFemale, armorList, weaponList)
	Utility.Wait(0.0)
	TMS_RestoreHandSpells(akActor)
    L("StartPlayerAnimatedRedress: AddSpell&Wearon")
	TMS_RestoreExtraEquipment(akActor)
	akActor.QueueNiNodeUpdate()
EndFunction

Event OnUpdate()

	If bBathPending
		Actor playerRef = Game.GetPlayer()
		If playerRef == None
			bBathPending = False
			Return
		EndIf

		If playerRef.IsInCombat()
			L("OnUpdate(Bath): player entered combat, cancel bath pending.")
			bBathPending = False
			Return
		EndIf

		If po3_sksefunctions.IsActorInWater(playerRef)
			L("OnUpdate(Bath): player entered water, starting bath branch.")
			bBathPending = False
			TMS_StartBathBranchSimple(playerRef)
			Return
		EndIf

		iBathPendingCount += 1
		If iBathPendingCount >= iBathPendingMaxChecks
			L("OnUpdate(Bath): bath pending timeout, fallback to normal redress.")
			bBathPending = False
			StartPlayerAnimatedRedress(playerRef)
			Return
		EndIf

		RegisterForSingleUpdate(fBathCheckInterval)
		Return
	EndIf
EndEvent

Function TMS_SnapshotHandSpells(Actor akActor)
    If akActor == None
        Return
	EndIf
    storedLeftHandSpell = akActor.GetEquippedObject(0)
    storedRightHandSpell = akActor.GetEquippedObject(1)

    If !(storedLeftHandSpell as Spell)
        storedLeftHandSpell = None
    EndIf
    If !(storedRightHandSpell as Spell)
        storedRightHandSpell = None
    EndIf

    L("TMS_SnapshotHandSpells: Captured Spells - L=" + storedLeftHandSpell + ", R=" + storedRightHandSpell)
EndFunction

Function TMS_RestoreHandSpells(Actor akActor)
    If akActor == None
        Return
    EndIf
    
    L("TMS_RestoreHandSpells: Restoring player spells")

    If storedLeftHandSpell
        akActor.EquipSpell(storedLeftHandSpell as Spell, 0)
    EndIf

    If storedRightHandSpell
        akActor.EquipSpell(storedRightHandSpell as Spell, 1)
    EndIf

    storedLeftHandSpell = None
    storedRightHandSpell = None
EndFunction

Bool Function IsDefeatBridgeEventRunning()
	If !EnableDefeatBridgeSoftBlock
		Return False
	EndIf

	If DefeatBridgePluginName == ""
		Return False
	EndIf

	If DefeatBridgeRunningGVFormID <= 0
		Return False
	EndIf

	If Game.GetModByName(DefeatBridgePluginName) == 255
		Return False
	EndIf

	GlobalVariable runningGV = Game.GetFormFromFile(DefeatBridgeRunningGVFormID, DefeatBridgePluginName) as GlobalVariable
	If runningGV == None
		Return False
	EndIf

	If runningGV.GetValueInt() > 0
		L("IsDefeatBridgeEventRunning: true")
		Return True
	EndIf

	Return False
EndFunction

Function TMS_DebugDumpCurrentOStimScene()
	Int tid = 0

	String sceneID = othread.GetScene(tid)
	ObjectReference furn = othread.GetFurniture(tid)
	String furnType = othread.GetFurnitureType(tid)

	L("========== IM OStim Scene Dump ==========")
	L("ThreadID = " + (tid as String))
	L("SceneID = " + sceneID)
	L("Furniture = " + (furn as String))
	L("FurnitureType = " + furnType)
	L("========================================")
EndFunction

Function SendBSCleanupAllSilent()
	Int handle = ModEvent.Create("TMS_BS_CleanupAllSilent")

	If handle > 0
		ModEvent.Send(handle)
		L("SendBSCleanupAllSilent: sent TMS_BS_CleanupAllSilent")
	Else
		L("SendBSCleanupAllSilent: ModEvent.Create failed")
	EndIf
EndFunction