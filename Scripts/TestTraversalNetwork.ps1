param(
    [string]$EngineRoot='D:\UE_5.8\Engine',
    [string]$ProjectRoot=(Split-Path -Parent $PSScriptRoot),
    [int]$Port=19787
)
$ErrorActionPreference='Stop'
$projectFile=Join-Path $ProjectRoot 'PADO.uproject'
$engineExe=Join-Path $EngineRoot 'Binaries\Win64\UnrealEditor.exe'
if(-not(Test-Path -LiteralPath $projectFile)){throw 'PADO.uproject not found'}
$token='Traversal_'+[DateTime]::UtcNow.ToString('yyyyMMdd_HHmmss')
$folder=Join-Path $ProjectRoot "Saved\TraversalNetwork\$token"
if(Test-Path -LiteralPath $folder){throw 'Use a new run token'}
New-Item -ItemType Directory -Path $folder -Force|Out-Null
$fixture='/Game/PADO/GASP/Traversal/Tests/L_PDTraversalTest'
$baseArgs=@(('"'+$projectFile+'"'),'-NoSplash','-NoSound','-NoLiveCoding','-unattended','-NullRHI','-LogCmds="LogPDTraversal Verbose"')
# Per-process local transport override; production Steam configuration is untouched.
$baseArgs+=@('-nosteam','-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=Null','-ini:Engine:[/Script/Engine.GameEngine]:NetDriverDefinitions="(DefName=GameNetDriver,DriverClassName=/Script/OnlineSubsystemUtils.IpNetDriver,DriverClassNameFallback=/Script/OnlineSubsystemUtils.IpNetDriver)"')
$owned=[Collections.Generic.List[Diagnostics.Process]]::new()
try {
    $serverArgs=@($baseArgs)+@($fixture,'-server',"-port=$Port",('-Abslog="'+(Join-Path $folder 'Server.log')+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+'"'))
    $server=Start-Process -FilePath $engineExe -ArgumentList $serverArgs -WindowStyle Hidden -PassThru
    $owned.Add($server)
    foreach($index in 1,2){
        $clientArgs=@($baseArgs)+@("127.0.0.1:$Port",'-game',('-Abslog="'+(Join-Path $folder "Client$index.log")+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+'"'))
        $owned.Add((Start-Process -FilePath $engineExe -ArgumentList $clientArgs -WindowStyle Hidden -PassThru))
    }
    $lateArgs=@($baseArgs)+@($fixture,'-game',('-Abslog="'+(Join-Path $folder 'LateClient.log')+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+' 127.0.0.1:'+ $Port+'"'))
    $owned.Add((Start-Process -FilePath $engineExe -ArgumentList $lateArgs -WindowStyle Hidden -PassThru))
    Write-Output "Started dedicated server and three clients. Results: $folder"
    $deadline=[DateTime]::UtcNow.AddSeconds(175)
    while([DateTime]::UtcNow -lt $deadline -and -not(Test-Path -LiteralPath (Join-Path $folder 'Finished.txt'))){
        if($server.HasExited){throw 'Verification server exited before completion; see Server.log'}
        Start-Sleep -Milliseconds 1000
    }
    if(-not(Test-Path -LiteralPath (Join-Path $folder 'Finished.txt'))){throw 'Separate-process verification timed out; see logs'}
    $results=@()
    foreach($file in Get-ChildItem -LiteralPath $folder -Filter 'Case_*.csv'){
        $rows=@(Import-Csv -LiteralPath $file.FullName)
        $authority=$rows|Where-Object Peer -eq Authority|Select-Object -First 1
        $index=[int]$authority.Index
        $valid=$rows.Count -eq 4
        foreach($row in $rows){
            $valid=$valid -and [int]$row.Index -eq $index -and [int]$row.Active -eq 0 -and [int]$row.ActiveSpecs -eq 0 -and [int]$row.Ignored -eq 0
            $valid=$valid -and [int]$row.Specs -eq $(if($row.Peer -eq 'Authority' -or [int]$row.Owner -eq 1){1}else{0})
            $valid=$valid -and [int]$row.Hands -eq $(if($index -eq 7){1}else{0})
            if($index -eq 6){if([int]$row.Owner -eq 1){$valid=$valid -and [double]$row.MaxVz -gt 200}}else{$valid=$valid -and [int]$row.SeenActive -eq 1}
            if($index -ne 4){
                $distance=[Math]::Sqrt([Math]::Pow(([double]$row.X-[double]$authority.X),2)+[Math]::Pow(([double]$row.Y-[double]$authority.Y),2)+[Math]::Pow(([double]$row.Z-[double]$authority.Z),2))
                $valid=$valid -and $distance -lt 15
            }
        }
        $results+= [pscustomobject]@{Case=$file.BaseName;Passed=[bool]$valid;Peers=$rows.Count}
    }
    $passed=$results.Count -eq 8 -and @($results|Where-Object Passed -eq $false).Count -eq 0
    @{Passed=$passed;Cases=$results;Processes=@($owned|ForEach-Object Id);LatencyMs=100;PacketLossPct=2}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $folder 'Summary.json')
    $results|Format-Table -AutoSize
    if(-not $passed){throw "A separate-process check failed; inspect $folder"}
} finally {
    foreach($process in $owned){
        if(-not $process.HasExited -and -not $process.WaitForExit(5000)){Stop-Process -Id $process.Id}
        $process.Dispose()
    }
}
