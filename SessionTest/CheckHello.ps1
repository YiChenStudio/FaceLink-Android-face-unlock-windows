Add-Type -AssemblyName System.Runtime.WindowsRuntime
$api=[Windows.Foundation.Metadata.ApiInformation,Windows.Foundation.FoundationContract,ContentType=WindowsRuntime]
$ns="Windows.Security.Authentication.Identity.Provider.SecondaryAuthenticationFactor"
foreach($t in "Registration","Authentication","Info"){try {$t; $api::IsTypePresent($ns+$t)}catch{$_.Exception.Message}}
$api::IsMethodPresent($ns+"Registration","RequestStartRegisteringDeviceAsync")
