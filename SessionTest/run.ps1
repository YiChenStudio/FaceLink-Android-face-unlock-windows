$ErrorActionPreference='Stop'
$report="C:\Program Files\FaceLinkSessionTest\probe.log"
$proc=Start-Process -FilePath (Resolve-Path ./Probe.exe).Path -Verb RunAs -ArgumentList '--check' -WindowStyle Hidden -PassThru
$prev=''
while(!$proc.HasExited){
 try{
  $data=[IO.File]::ReadAllText($report)
  if($data -and $data -ne $prev){$data|Set-Content session.log;$prev=$data;Write-Output ($data.Trim().Split("`n")[-1])}
 }catch{}
 Start-Sleep -Milliseconds 300
}
"EXIT $($proc.ExitCode)"

