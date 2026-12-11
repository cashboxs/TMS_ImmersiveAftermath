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

Int iP2RedressToken = 0
Int iP3OwnedToken = 0
Bool bP3Dressing = False
Bool bP3Preparing = False
Bool bP3BedExitPending = False
Int iP3FastBedToken = 0
ObjectReference p3BedRef = None
Int iP3BedApproachChecks = 0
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
	iP2RedressToken = 0
	iP3OwnedToken = 0
	bP3Dressing = False
	bP3Preparing = False
	bP3BedExitPending = False
	iP3FastBedToken = 0
	p3BedRef = None
	bBathPending = False
	bBathCancelRequested = True
EndFunction

Function OnIMRestoreControl(String eventName, String strArg, Float numArg, Form sender)
	Bool hadAftercare = iP3OwnedToken > 0 || bBathPending || bWaitingBedExit || bPlayerAISleepRunning
	bBathCancelRequested = True
	bBathPending = False
	bWaitingBedExit = False
	bP3BedExitPending = False
	iP3FastBedToken = 0
	TMS_IANativeUtils.CancelPostEndReStrip()
	StopPlayerAISleep(False)
	If !bBathBranchActive && !bP3Dressing
		If hadAftercare && !bP3Preparing
			TMS_P3Restore(Game.GetPlayer(), False)
		EndIf
		TMS_IANativeUtils.FinishP2Redress(0)
	EndIf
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
	Return TMS_IsTimedTransitionActive(ResolveATJPluginFileName(), ATJJoinActiveGVFormID, ATJJoinUntilGVFormID)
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
	Return TMS_IsTimedTransitionActive(FSPluginFileName, FSAddonMiniActiveGVFormID, FSAddonMiniUntilGVFormID)
EndFunction

Bool Function TMS_IsTimedTransitionActive(String pluginName, Int activeFormID, Int untilFormID)
	If pluginName == ""
		Return False
	EndIf
	GlobalVariable activeGV = Game.GetFormFromFile(activeFormID, pluginName) as GlobalVariable
	If !activeGV || activeGV.GetValueInt() != 1
		Return False
	EndIf
	GlobalVariable untilGV = Game.GetFormFromFile(untilFormID, pluginName) as GlobalVariable
	If !untilGV
		Return True
	EndIf

	Float untilTime = untilGV.GetValue()
	Return untilTime <= 0.0 || Utility.GetCurrentRealTime() <= untilTime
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
	If iP3OwnedToken > 0 || bP3Preparing || bP3Dressing || bBathBranchActive || bBathPending || bWaitingBedExit || bPlayerAISleepRunning
		bBathCancelRequested = True
		bBathPending = False
		bWaitingBedExit = False
		bP3BedExitPending = False
		iP3FastBedToken = 0
		TMS_IANativeUtils.CancelPostEndReStrip()
		If bPlayerAISleepRunning
			StopPlayerAISleep(False)
		EndIf
		If iP3OwnedToken > 0
			TMS_P2Finish(iP3OwnedToken)
			iP3OwnedToken = 0
		EndIf
		L("Aftercare new scene during previous aftercare: pass through")
		Return
	EndIf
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
	Form[] startEquipped = TMS_RecordExtraEquipment(playerRef)
	iP2RedressToken = 0
	If ((bEnableRomanceBranch && EnablePlayerAnimatedRedress) || bEnableSleepBranch || bEnableBathBranch) && TMS_ExtraClothingList && !IsDefeatBridgeEventRunning() && !IsDBEventRunning()
		iP2RedressToken = TMS_IANativeUtils.ArmP3aRedress(startEquipped, storedBody, storedHands, storedFeet, storedHead)
		L("Redress ARM result token=" + iP2RedressToken)
	Else
		L("Redress ARM skipped: romance=" + bEnableRomanceBranch + " redress=" + EnablePlayerAnimatedRedress + " sleep=" + bEnableSleepBranch + " bath=" + bEnableBathBranch + " extraList=" + (TMS_ExtraClothingList != None))
	EndIf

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

	Int p2Token = iP2RedressToken
	iP2RedressToken = 0
	bIMSceneAccepted = False
	iIMSceneThread = -1
	If p2Token <= 0
		ClearOStimSceneStateForSoftSkip("no capture ownership; leave equipment to OStim")
		Return
	EndIf
	TMS_SyncRuntimeSettings()
	Actor playerRef = Game.GetPlayer()
	If playerRef == None
		TMS_P2Finish(p2Token)
		Return
	EndIf

	If IsDefeatBridgeEventRunning()
		TMS_P2Finish(p2Token)
		L("OnOStimEnd: skipped because DefeatBridge event is running.")
		sceneBedRef = None
		bSceneHasSleepableBed = False
		bWaitingBedExit = False
		Return
	EndIf

	If IsATJJoinActive()
		TMS_P2Finish(p2Token)
		ClearOStimSceneStateForSoftSkip("OnOStimEnd: ATJ join transition active")
		L("OnOStimEnd skipped: ATJ join transition active")
		Return
	EndIf

	If IsFSAddonMiniActive()
		TMS_P2Finish(p2Token)
		ClearOStimSceneStateForSoftSkip("OnOStimEnd: FS addon mini active")
		L("OnOStimEnd skipped: FS addon mini active")
		Return
	EndIf

	If !TMS_IANativeUtils.GetEnableIM() || IsDBEventRunning()
		TMS_P2Finish(p2Token)
		Return
	EndIf

	Bool wantsBath = bEnableBathBranch && !playerRef.IsInCombat() && TMS_HasNearbyBathWater(playerRef) && playerRef.GetActorBase().GetSex() == 1 && TMS_BathStateSpell != None
	Bool wantsSleep = bEnableSleepBranch && bSceneHasSleepableBed && sceneBedRef != None && BedExitEventName != ""
	If wantsSleep && bUseAISleepBed && !TMS_AfterSceneBedAlias
		wantsSleep = False
	ElseIf wantsSleep && !bUseAISleepBed && !TMS_BedProneIdle
		wantsSleep = False
	EndIf
	Bool wantsDress = bEnableRomanceBranch && EnablePlayerAnimatedRedress
	If playerRef.IsInCombat() || (!wantsBath && !wantsSleep && !wantsDress)
		ClearOStimSceneStateForSoftSkip("no eligible aftermath")
		Armor[] passRecords = TMS_IANativeUtils.ClaimP2Redress(p2Token)
		If TMS_IANativeUtils.IsP2Claimed(p2Token)
			iP3OwnedToken = p2Token
			TMS_P2ApplyRecords(playerRef, passRecords)
			TMS_P3Restore(playerRef, False)
		Else
			TMS_P2Finish(p2Token)
		EndIf
		Return
	EndIf
	bP3Preparing = True
	Bool fastBed = False
	ObjectReference fastTarget = None
	Idle fastIdle = None
	If wantsSleep && !wantsBath && !bUseAISleepBed && BedSceneFadeDelay <= 0.0
		p3BedRef = sceneBedRef
		bP3BedExitPending = False
		iP3FastBedToken = p2Token
		bWaitingBedExit = RegisterForAnimationEvent(playerRef as ObjectReference, BedExitEventName)
		If bWaitingBedExit
			fastBed = True
			fastTarget = p3BedRef
			fastIdle = TMS_BedProneIdle
			L("Aftercare fast bed prepare queued")
		Else
			p3BedRef = None
			iP3FastBedToken = 0
			L("Aftercare fast bed registration failed; using existing branch")
		EndIf
	EndIf

	If !TMS_IANativeUtils.PrepareP3a(playerRef, p2Token, fastTarget, fastIdle, BedMaxDistanceForBedScene)
		TMS_AbortPreparation(playerRef, p2Token, fastBed)
		Return
	EndIf
	Int prepWait = 0
	While TMS_IANativeUtils.GetP3PrepareStatus() == 1 && prepWait < 30
		Utility.Wait(0.05)
		prepWait += 1
	EndWhile
	If TMS_IANativeUtils.GetP3PrepareStatus() != 2
		TMS_IANativeUtils.CancelPostEndReStrip()
		TMS_AbortPreparation(playerRef, p2Token, fastBed)
		Return
	EndIf
	Armor[] records = TMS_IANativeUtils.ClaimP2Redress(p2Token)
	If !TMS_IANativeUtils.IsP2Claimed(p2Token)
		TMS_AbortPreparation(playerRef, p2Token, fastBed)
		Return
	EndIf
	iP3OwnedToken = p2Token
	TMS_P2ApplyRecords(playerRef, records)
	L("Aftercare prepared and claimed token=" + p2Token)
	If fastBed
		Int bedStatus = TMS_IANativeUtils.GetP3aBedStatus(p2Token)
		If TMS_P3SceneBusy() || !TMS_IANativeUtils.IsP2Claimed(p2Token) || !bWaitingBedExit || !p3BedRef || bedStatus < 2
			bP3Preparing = False
			TMS_P3AbortBed(playerRef)
			Return
		EndIf
		If bedStatus == 3
			L("Aftercare native idle not accepted; script idle fallback")
			If playerRef.GetDistance(p3BedRef) > BedMaxDistanceForBedScene || !TMS_PlayBedProneIdle(playerRef, p3BedRef)
				bP3Preparing = False
				TMS_P3AbortBed(playerRef)
				Return
			EndIf
		EndIf
		sceneBedRef = None
		bSceneHasSleepableBed = False
		iP3BedApproachChecks = 0
		bP3Preparing = False
		L("Aftercare fast bed ready token=" + p2Token + " status=" + bedStatus)
		If bP3BedExitPending
			TMS_P3HandleBedExit(playerRef)
		ElseIf bWaitingBedExit
			RegisterForSingleUpdate(1.0)
		EndIf
		Return
	EndIf
	bP3Preparing = False
	If TMS_P3SceneBusy() || !TMS_IANativeUtils.IsP2Claimed(p2Token)
		TMS_P2Finish(p2Token)
		iP3OwnedToken = 0
		Return
	EndIf

	If wantsBath && TMS_TryScheduleBath(playerRef)
		ClearOStimSceneStateForSoftSkip("bath pending")
		Return
	EndIf

	If wantsSleep
		p3BedRef = sceneBedRef
		If BedSceneFadeDelay > 0.0
			Utility.Wait(BedSceneFadeDelay)
		EndIf
		If TMS_P3SceneBusy() || !TMS_IANativeUtils.IsP2Claimed(p2Token)
			TMS_P3Restore(playerRef, False)
			Return
		EndIf
		bWaitingBedExit = RegisterForAnimationEvent(playerRef as ObjectReference, BedExitEventName)
		If !bWaitingBedExit
			TMS_P3AbortBed(playerRef)
			Return
		EndIf
		iP3BedApproachChecks = 0
		If bUseAISleepBed
			StartPlayerAISleep(playerRef, p3BedRef)
		Else
			If !TMS_IANativeUtils.BeginP3Move(playerRef, p3BedRef)
				TMS_P3AbortBed(playerRef)
				Return
			EndIf
			Int moveWait = 0
			While TMS_IANativeUtils.GetP3MoveStatus() == 1 && moveWait < 30
				Utility.Wait(0.05)
				moveWait += 1
			EndWhile
			If TMS_IANativeUtils.GetP3MoveStatus() != 2 || !p3BedRef || playerRef.GetDistance(p3BedRef) > BedMaxDistanceForBedScene || TMS_P3SceneBusy()
				TMS_P3AbortBed(playerRef)
				Return
			EndIf
			If !TMS_PlayBedProneIdle(playerRef, p3BedRef)
				TMS_P3AbortBed(playerRef)
				Return
			EndIf
		EndIf
		sceneBedRef = None
		bSceneHasSleepableBed = False
		RegisterForSingleUpdate(1.0)
		Return
	EndIf

	ClearOStimSceneStateForSoftSkip("direct redress")
	If RedressDelayOnEnd > 0.0
		bP3Preparing = True
		Utility.Wait(RedressDelayOnEnd)
		bP3Preparing = False
	EndIf
	If iP3OwnedToken != p2Token
		TMS_P2Finish(p2Token)
		Return
	EndIf
	TMS_P3Restore(playerRef, wantsDress)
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

	If bP3Preparing
		If TMS_IANativeUtils.GetP3aBedStatus(iP3FastBedToken) >= 2
			bP3BedExitPending = True
			L("P3a bed exit deferred until equipment claim")
		EndIf
		Return
	EndIf
	TMS_P3HandleBedExit(playerRef)
EndEvent

Function TMS_P3HandleBedExit(Actor playerRef)
	If !bWaitingBedExit
		bP3BedExitPending = False
		Return
	EndIf
	bP3BedExitPending = False
	iP3FastBedToken = 0
	L("OnAnimationEvent: bed exit event received, waiting " + (BedExitRedressDelay as String))
	bWaitingBedExit = False
	UnregisterForAnimationEvent(playerRef as ObjectReference, BedExitEventName)
	p3BedRef = None
	Utility.Wait(BedExitRedressDelay)
	TMS_P3Restore(playerRef, True)
EndFunction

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

Bool Function TMS_PlayBedProneIdle(Actor akActor, ObjectReference bedRef)
	If akActor == None || bedRef == None
		Return False
	EndIf

	akActor.StopCombat()
	akActor.StopCombatAlarm()
	akActor.InterruptCast()
	L("TMS_PlayBedProneIdle: native move already handled, playing bed prone idle on bed " + (bedRef as String))
	If TMS_BedProneIdle
		Return akActor.PlayIdle(TMS_BedProneIdle)
	Else
		L("TMS_PlayBedProneIdle: TMS_BedProneIdle is None.")
		Return False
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
	If !bDebug
		Return False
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
	If !bEnableBathBranch || !akActor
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
	Float exitStartedAt = Utility.GetCurrentRealTime()
	TMS_IANativeUtils.StopBathDialogue(!abRedress)
	L("BathExit: audio cleanup at +" + ((Utility.GetCurrentRealTime() - exitStartedAt) as String))
	TMS_StopBathAnimation(akActor)
	L("BathExit: default state sent at +" + ((Utility.GetCurrentRealTime() - exitStartedAt) as String))
	If akActor != None && TMS_BathStateSpell != None
		akActor.RemoveSpell(TMS_BathStateSpell)
	EndIf

	bBathPending = False
	iBathPendingCount = 0
	bBathBranchActive = False
	If abRedress && akActor != None
		SendBSCleanupAllSilent()
	EndIf
	If abRedress || iP3OwnedToken > 0
		L("BathExit: restore dispatch at +" + ((Utility.GetCurrentRealTime() - exitStartedAt) as String))
		TMS_P3Restore(akActor, abRedress)
	EndIf
EndFunction

Function TMS_StartBathBranchSimple(Actor akActor)
	TMS_SyncRuntimeSettings()
	If !bEnableBathBranch || !akActor
		TMS_P3Restore(akActor, False)
		Return
	EndIf
	If TMS_BathStateSpell == None
		L("TMS_StartBathBranchSimple: TMS_BathStateSpell is None, abort.")
		TMS_P3Restore(akActor, False)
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
		TMS_P3Restore(akActor, False)
		Return
	EndIf
	String bathEvent = TMS_GetMalignisEvent(currentBathMode)
	If bathEvent == ""
		L("TMS_StartBathBranchSimple: invalid Malignis mode, abort")
		bBathBranchActive = False
		TMS_P3Restore(akActor, False)
		Return
	EndIf
	L("TMS_StartBathBranchSimple: sending Malignis event " + bathEvent)
	Float bathStartedAt = Utility.GetCurrentRealTime()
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

	Float targetDuration = TMS_GetMalignisDuration(currentBathMode)
	L("TMS_StartBathBranchSimple: setup elapsed=" + ((Utility.GetCurrentRealTime() - bathStartedAt) as String))
	L("TMS_StartBathBranchSimple: target duration=" + (targetDuration as String))
	Float elapsed = Utility.GetCurrentRealTime() - bathStartedAt
	While elapsed < targetDuration
		Float step = 0.25
		If targetDuration - elapsed < step
			step = targetDuration - elapsed
		EndIf
		Utility.Wait(step)
		elapsed = Utility.GetCurrentRealTime() - bathStartedAt
		If bBathCancelRequested || !bBathBranchActive || TMS_P3SceneBusy()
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
		If bBathCancelRequested || TMS_P3SceneBusy() || akActor.IsInCombat() || !po3_sksefunctions.IsActorInWater(akActor)
			TMS_EndBathBranchSimple(akActor, False)
			Return
		EndIf
	EndIf
	L("TMS_StartBathBranchSimple: elapsed=" + ((Utility.GetCurrentRealTime() - bathStartedAt) as String) + " target=" + (targetDuration as String))
	L("TMS_StartBathBranchSimple: bath finished normally, starting redress.")
	TMS_EndBathBranchSimple(akActor, True)
	L("TMS_StartBathBranchSimple: bath branch finished cleanly.")
EndFunction

Bool Function TMS_P3SceneBusy()
	Return TMS_IANativeUtils.IsP3SceneActive()
EndFunction

Function TMS_P3aClearBedSetup(Actor akActor)
	bWaitingBedExit = False
	bP3BedExitPending = False
	iP3FastBedToken = 0
	p3BedRef = None
	If akActor && BedExitEventName != ""
		UnregisterForAnimationEvent(akActor as ObjectReference, BedExitEventName)
	EndIf
EndFunction

Function TMS_AbortPreparation(Actor akActor, Int token, Bool fastBed)
	If fastBed
		TMS_P3aClearBedSetup(akActor)
	EndIf
	TMS_P2Finish(token)
	bP3Preparing = False
EndFunction

Function TMS_P3AbortBed(Actor akActor)
	TMS_P3aClearBedSetup(akActor)
	TMS_IANativeUtils.CancelPostEndReStrip()
	If bPlayerAISleepRunning
		StopPlayerAISleep(False)
	EndIf
	TMS_P3Restore(akActor, False)
EndFunction

Function TMS_P3Restore(Actor akActor, Bool animate)
	If bP3Dressing
		Return
	EndIf
	Int token = iP3OwnedToken
	If !akActor || token <= 0 || TMS_P3SceneBusy() || !TMS_IANativeUtils.IsP2Claimed(token)
		TMS_P2Finish(token)
		iP3OwnedToken = 0
		Return
	EndIf
	bP3Dressing = True
	If animate && TMS_IANativeUtils.GetEnableAnimatedRedress() && !akActor.IsInCombat()
		StartPlayerAnimatedRedress(akActor, token > 0)
	Else
		If storedBody && akActor.GetItemCount(storedBody) > 0 && !akActor.IsEquipped(storedBody)
			akActor.EquipItem(storedBody, False, True)
		EndIf
		If storedFeet && akActor.GetItemCount(storedFeet) > 0 && !akActor.IsEquipped(storedFeet)
			akActor.EquipItem(storedFeet, False, True)
		EndIf
		If storedHands && akActor.GetItemCount(storedHands) > 0 && !akActor.IsEquipped(storedHands)
			akActor.EquipItem(storedHands, False, True)
		EndIf
		If storedHead && akActor.GetItemCount(storedHead) > 0 && !akActor.IsEquipped(storedHead)
			akActor.EquipItem(storedHead, False, True)
		EndIf
		TMS_RestoreEquipmentTail(akActor)
	EndIf
	TMS_P2Finish(token)
	If iP3OwnedToken == token
		iP3OwnedToken = 0
	EndIf
	bP3Dressing = False
	L("Aftercare script restore submitted token=" + token)
EndFunction

Function TMS_P2Finish(Int token)
	If token > 0
		TMS_IANativeUtils.FinishP2Redress(token)
	EndIf
EndFunction

Function TMS_P2ApplyRecords(Actor akActor, Armor[] records)
	storedBody = None
	storedHands = None
	storedFeet = None
	storedHead = None
	bSnapshotValid = False
	TMS_ClearExtraEquipment()
	If !records
		L("Redress final armor list empty")
		Return
	EndIf
	Int i = 0
	While i < records.Length
		Armor piece = records[i]
		If piece && akActor.GetItemCount(piece) > 0
			Int mask = piece.GetSlotMask()
			If mask != 0 && Math.LogicalAnd(mask, 5244928) == 0
				If !storedBody && Math.LogicalAnd(mask, 4) != 0
					storedBody = piece
				ElseIf !storedHands && Math.LogicalAnd(mask, 8) != 0
					storedHands = piece
				ElseIf !storedFeet && Math.LogicalAnd(mask, 128) != 0
					storedFeet = piece
				ElseIf !storedHead && Math.LogicalAnd(mask, 1) != 0
					storedHead = piece
				ElseIf TMS_ExtraClothingList
					TMS_ExtraClothingList.AddForm(piece)
				EndIf
			EndIf
		EndIf
		i += 1
	EndWhile
	bSnapshotValid = storedBody != None || storedHands != None || storedFeet != None || storedHead != None
	L("Redress final armor records applied: " + records.Length)
EndFunction

Function TMS_P2EmergencyRestore()
	TMS_IANativeUtils.FinishP2Redress(0)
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

Form[] Function TMS_RecordExtraEquipment(Actor akActor)
	Form[] empty = new Form[1]
	If akActor == None
		Return empty
	EndIf
	If TMS_ExtraClothingList == None
		L("TMS_RecordExtraEquipment: TMS_ExtraClothingList is none, skip extra snapshot.")
		Return empty
	EndIf

	TMS_ClearExtraEquipment()
	Form[] equippedForms = po3_sksefunctions.AddAllEquippedItemsToArray(akActor)
	If !equippedForms
		L("TMS_RecordExtraEquipment: equippedForms is none, skip extra snapshot.")
		Return empty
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
	Return equippedForms
EndFunction

Function TMS_ClearExtraEquipment()
	If TMS_ExtraClothingList
		TMS_ExtraClothingList.Revert()
	EndIf
EndFunction

Function TMS_RestoreExtraEquipment(Actor akActor)
	If !akActor || !TMS_ExtraClothingList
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
		If piece != None && akActor.GetItemCount(piece) > 0 && !akActor.IsEquipped(piece)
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

Function StartPlayerAnimatedRedress(Actor akActor, Bool p2Active = False)
	If akActor == None
		Return
	EndIf

	If storedBody == None && storedFeet == None && storedHands == None && storedHead == None
		L("StartPlayerAnimatedRedress: no core armor snapshot, skip OUndress.")
		TMS_RestoreEquipmentTail(akActor)
		Return
	EndIf

	L("StartPlayerAnimatedRedress: building armor list after native post-end strip.")
	Armor[] armorList = BuildArmorArray()
	Int sex = akActor.GetLeveledActorBase().GetSex()
	Bool isFemale = (sex == 1)
	L("Calling OUndress.AnimateRedress: isFemale=" + (isFemale as String) + ", armorCount=" + (armorList.Length as String))
	Form[] weaponList = new Form[4]
	Float redressStartedAt = Utility.GetCurrentRealTime()
	oundress.AnimateRedress(akActor, isFemale, armorList, weaponList)
	L("OUndress.AnimateRedress returned after " + ((Utility.GetCurrentRealTime() - redressStartedAt) as String))
	If TMS_P3SceneBusy() || (p2Active && !TMS_IANativeUtils.IsP2Claimed(iP3OwnedToken))
		Return
	EndIf
	Utility.Wait(0.0)
	TMS_RestoreEquipmentTail(akActor)
EndFunction

Function TMS_RestoreEquipmentTail(Actor akActor)
	TMS_RestoreHandSpells(akActor)
	TMS_RestoreExtraEquipment(akActor)
	akActor.QueueNiNodeUpdate()
EndFunction

Event OnUpdate()
	If bWaitingBedExit
		Actor bedActor = Game.GetPlayer()
		If !bedActor || !p3BedRef || bedActor.IsInCombat() || TMS_P3SceneBusy()
			TMS_P3AbortBed(bedActor)
			Return
		EndIf
		If bPlayerAISleepRunning
			iP3BedApproachChecks += 1
			If iP3BedApproachChecks >= 30
				L("P3 AI bed approach timeout")
				TMS_P3AbortBed(bedActor)
				Return
			EndIf
		ElseIf bedActor.GetDistance(p3BedRef) > BedMaxDistanceForBedScene
			TMS_P3AbortBed(bedActor)
			Return
		EndIf
		RegisterForSingleUpdate(1.0)
		Return
	EndIf

	If bBathPending
		Actor playerRef = Game.GetPlayer()
		If !playerRef || playerRef.IsInCombat() || TMS_P3SceneBusy()
			L("OnUpdate(Bath): no actor/combat/new thread, cancel bath pending.")
			bBathPending = False
			TMS_P3Restore(playerRef, False)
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
			TMS_P3Restore(playerRef, True)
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
	If !EnableDefeatBridgeSoftBlock || DefeatBridgePluginName == "" || DefeatBridgeRunningGVFormID <= 0 || Game.GetModByName(DefeatBridgePluginName) == 255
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
