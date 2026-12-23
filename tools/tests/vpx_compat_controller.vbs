Option Explicit
Dim GameTime, Controller, KikiEosCount, KikiEosClosed(1), swLLFlip, permissionSeen
Const ForkWindow = 10.8
Class FakeController
    Private motor(3), states(80)
    Public pulse, permission, delta, general
    Public Property Get contact(ByVal n)
        contact = states(n)
    End Property
    Public Sub Drive(ByVal d)
        motor(1) = d
    End Sub
    Public Property Get Servo(ByVal n)
        Servo = motor(n)
    End Property
    Public Property Let Switch(ByVal n, ByVal closed)
        states(n) = closed
    End Property
    Public Sub PulseSwitch(ByVal n)
        pulse = n
    End Sub
    Public Function GetSwitchRule(ByVal s, ByVal d)
        GetSwitchRule = permission
    End Function
    Public Property Get ChangedLamps()
        ChangedLamps = delta
        delta = Empty
    End Property
    Public Property Get ChangedGIStrings()
        ChangedGIStrings = general
        general = Empty
    End Property
    Public Property Get Lamp(ByVal n)
        Lamp = 4
    End Property
    Public Property Get GIString(ByVal n)
        GIString = 255
    End Property
End Class
Sub KikiTick
End Sub
Sub GameOnChanged(ByVal enabled)
    permissionSeen = enabled
End Sub
Sub AssertTrue(ByVal ok, ByVal message)
    If Not ok Then Err.Raise 5, "test", message
End Sub
Set Controller = New FakeController
Dim i, result, lamps(0, 1), gi(0, 1)
GameTime = 0
KikiEosCount = 2
CompatReset
AssertTrue Controller.contact(61), "Home must be made at boot"
AssertTrue Not Controller.contact(62), "Mid at boot"
Controller.Drive 1
Controller.permission = 1
For i = 1 To 50
    GameTime = GameTime + 20
    CompatTick
Next
AssertTrue Controller.contact(62) And Not Controller.contact(61), "Mid forward"
AssertTrue permissionSeen, "GameOn enabled"
Controller.permission = -1
Controller.Drive 0
GameTime = GameTime + 200
CompatTick
AssertTrue Abs(CompatAngle - 120) < 0.01 And permissionSeen, "Brake and unknown rule"
Controller.Drive -1
For i = 1 To 100
    GameTime = GameTime + 20
    CompatTick
Next
AssertTrue Controller.contact(63) And Not Controller.contact(62), "Reverse and wrap"
Controller.Drive 0
Controller.permission = 0
GameTime = GameTime + 100
CompatTick
AssertTrue Not permissionSeen And Controller.contact(63), "Power off"
CompatHold 15, True
CompatPulse 38
Controller.Switch(15) = False
Controller.Switch(63) = False
KikiEosClosed(0) = True
CompatReset
AssertTrue Controller.contact(15) And Controller.contact(63) And IsEmpty(KikiEosClosed(0)), "Reset"
AssertTrue Controller.pulse = 38, "Target pulse"
On Error Resume Next
CompatHold 61, True
If Err.Number = 0 Then WScript.Quit 9
Err.Clear
On Error Goto 0
result = CompatLighting()
AssertTrue result(0, 1) = 4 And result(UBound(result), 1) = 255, "First paint"
lamps(0, 0) = 2 : lamps(0, 1) = 9
gi(0, 0) = 188 : gi(0, 1) = 27
Controller.delta = lamps
Controller.general = gi
result = CompatLighting()
AssertTrue UBound(result) = 1 And result(0, 1) = 9 And result(1, 1) = 27, "Combined levels"
AssertTrue IsEmpty(CompatLighting()), "Queue drained"
Controller.general = gi
result = CompatLighting()
AssertTrue result(0, 0) = 188, "GI alone"
WScript.Echo "ok"
