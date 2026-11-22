Scriptname TMS_ImmersiveAftermathPlayerAlias extends ReferenceAlias

Bool Property bDebug = False Auto
Int SceneDumpKey = 65

Event OnInit()
EndEvent

Event OnPlayerLoadGame()
EndEvent

Event OnKeyDown(Int keyCode)
	If keyCode == SceneDumpKey
		TMS_DumpCurrentOStimScene()
		Return
	EndIf

	If keyCode <= 0
		Return
	EndIf
EndEvent

Function L(String msg)
	If bDebug
		Debug.Trace("[TMS IM Alias] " + msg, 0)
	EndIf
EndFunction


Function TMS_DumpCurrentOStimScene()
	Int tid = 0

	If !OThread.IsRunning(tid)
		L("SceneDump: no running player thread.")
		Debug.Notification("SceneDump: no running OStim thread.")
		Return
	EndIf

	String sceneID = OThread.GetScene(tid)
	String furnitureType = OThread.GetFurnitureType(tid)
	ObjectReference furnitureRef = OThread.GetFurniture(tid)

	L("SceneDump: scene=" + sceneID)
	L("SceneDump: furniture=" + (furnitureRef as String) + ", type=" + furnitureType)

	Debug.Notification("OStim Scene: " + sceneID)
EndFunction
