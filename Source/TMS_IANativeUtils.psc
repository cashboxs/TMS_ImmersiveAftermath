Scriptname TMS_IANativeUtils Hidden

Function CancelPostEndReStrip() Global Native

Bool Function GetEnableIM() Global Native
Int Function GetBathAnimationMode() Global Native
Bool Function GetEnableSleepBranch() Global Native
Bool Function GetUseAISleepBed() Global Native
Bool Function GetEnableAnimatedRedress() Global Native
Bool Function GetEnableBathBranch() Global Native
Bool Function GetDebugLogging() Global Native
Float Function GetBathPendingWindowSeconds() Global Native

Bool Function PlayBathDialogue(Actor akActor) Global Native
Function StopBathDialogue(Bool stopMusic = True) Global Native
Bool Function ReloadBathDialogue() Global Native

Bool Function IsP2Claimed(Int token) Global Native
Int Function ArmP3aRedress(Form[] originalForms, Armor originalBody, Armor originalHands, Armor originalFeet, Armor originalHead) Global Native
Armor[] Function ClaimP2Redress(Int token) Global Native
Function FinishP2Redress(Int token) Global Native

Bool Function PrepareP3a(Actor akActor, Int token, ObjectReference target, Idle bedIdle, Float maxDistance) Global Native
Int Function GetP3PrepareStatus() Global Native
Int Function GetP3aBedStatus(Int token) Global Native
Bool Function BeginP3Move(Actor akActor, ObjectReference target) Global Native
Int Function GetP3MoveStatus() Global Native
Bool Function IsP3SceneActive() Global Native
