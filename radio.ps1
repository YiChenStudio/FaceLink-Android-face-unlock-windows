Add-Type -AssemblyName System.Runtime.WindowsRuntime
$radioType = [Windows.Devices.Radios.Radio,Windows.System.Devices,ContentType=WindowsRuntime]
function Wait-RadioTask($op,$type) {
 $method=[System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {$_.Name -eq 'AsTask' -and $_.IsGenericMethod -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'} | Select-Object -First 1
 $method.MakeGenericMethod($type).Invoke($null,@($op)).GetAwaiter().GetResult()
}
$access=[Windows.Devices.Radios.RadioAccessStatus,Windows.System.Devices,ContentType=WindowsRuntime]
Wait-RadioTask ($radioType::RequestAccessAsync()) $access
foreach ($r in (Wait-RadioTask ($radioType::GetRadiosAsync()) ([System.Collections.Generic.IReadOnlyList[Windows.Devices.Radios.Radio]]))) {
 if ($r.Kind -eq 'Bluetooth') { $r.State; if ($r.State -eq 'Off') { Wait-RadioTask ($r.SetStateAsync('On')) $access } }
}
