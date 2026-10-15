param(
    [string]$EngineRoot='D:\UE_5.8\Engine',
    [string]$ProjectRoot=(Split-Path -Parent $PSScriptRoot),
    [int]$Port=19787,
    [string]$DerivedDataCache=''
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
$baseArgs=@(('"'+$projectFile+'"'),'-NoSplash','-NoSound','-NoLiveCoding','-unattended','-NullRHI','-DisablePlugins=NarshaMCP','-LogCmds="LogPDTraversal Verbose"')
if($DerivedDataCache){$baseArgs+=('-ddc='+$DerivedDataCache)}
# Per-process local transport override; production Steam configuration is untouched.
$baseArgs+=@('-nosteam','-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=Null','-ini:Engine:[/Script/Engine.GameEngine]:NetDriverDefinitions="(DefName=GameNetDriver,DriverClassName=/Script/OnlineSubsystemUtils.IpNetDriver,DriverClassNameFallback=/Script/OnlineSubsystemUtils.IpNetDriver)"')
$owned=[Collections.Generic.List[Diagnostics.Process]]::new()
try {
    $serverArgs=@($baseArgs)+@($fixture,'-server',"-port=$Port",('-Abslog="'+(Join-Path $folder 'Server.log')+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+'"'))
    $server=Start-Process -FilePath $engineExe -ArgumentList $serverArgs -WindowStyle Hidden -PassThru
    $owned.Add($server)
    # First asset/index loads can exceed the client's 20-second initial connect timeout.
    # Wait for the server's port and initial console command before creating connections.
    $serverLog=Join-Path $folder 'Server.log'
    $readyDeadline=[DateTime]::UtcNow.AddSeconds(90)
    $serverReady=$false
    while([DateTime]::UtcNow -lt $readyDeadline){
        if($server.HasExited){throw 'Verification server exited during startup; see Server.log'}
        if(Test-Path -LiteralPath $serverLog){
            $startup=Get-Content -LiteralPath $serverLog -Raw
            if($startup -and $startup.Contains("listening on port $Port") -and $startup.Contains('t.MaxFPS = "60"')){
                $serverReady=$true
                break
            }
        }
        Start-Sleep -Milliseconds 500
    }
    if(-not $serverReady){throw 'Verification server did not become ready; see Server.log'}
    foreach($index in 1,2){
        $clientArgs=@($baseArgs)+@("127.0.0.1:$Port",'-game',('-Abslog="'+(Join-Path $folder "Client$index.log")+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+'"'))
        $owned.Add((Start-Process -FilePath $engineExe -ArgumentList $clientArgs -WindowStyle Hidden -PassThru))
    }
    $lateArgs=@($baseArgs)+@($fixture,'-game',('-Abslog="'+(Join-Path $folder 'LateClient.log')+'"'),('-ExecCmds="t.MaxFPS 60,PD.Traversal.Verify '+$token+' 127.0.0.1:'+ $Port+'"'))
    $owned.Add((Start-Process -FilePath $engineExe -ArgumentList $lateArgs -WindowStyle Hidden -PassThru))
    Write-Output "Started dedicated server and three clients. Results: $folder"
    $deadline=[DateTime]::UtcNow.AddSeconds(235)
    while([DateTime]::UtcNow -lt $deadline -and -not(Test-Path -LiteralPath (Join-Path $folder 'Finished.txt'))){
        if($server.HasExited){throw 'Verification server exited before completion; see Server.log'}
        Start-Sleep -Milliseconds 1000
    }
    if(-not(Test-Path -LiteralPath (Join-Path $folder 'Finished.txt'))){throw 'Separate-process verification timed out; see logs'}
    $results=@()
    $expectedCases=@('ClimbLateJoin','Hurdle','Knockback','AfterKnockback','DestroyRespawn','AfterRespawn',
        'EmptyFallback','CrouchAutoExitHurdle','CrouchReenterDuringHurdle','CrouchLowCeiling','CrouchKnockback','Death')
    foreach($file in Get-ChildItem -LiteralPath $folder -Filter 'Case_*.csv'){
        $rows=@(Import-Csv -LiteralPath $file.FullName)
        $authority=$rows|Where-Object Peer -eq Authority|Select-Object -First 1
        $index=[int]$authority.Index
        $caseName=$file.BaseName -replace '^Case_[0-9]+_',''
        $failures=[Collections.Generic.List[string]]::new()
        if($rows.Count -ne 4){$failures.Add("Expected four peers, found $($rows.Count)")}
        if($index -lt 0 -or $index -ge $expectedCases.Count -or $expectedCases[$index] -ne $caseName){$failures.Add('Unexpected case name or index')}
        if(Test-Path -LiteralPath (Join-Path $folder "SetupTimeout_$index.txt")){$failures.Add('Crouch readiness timed out before jump')}
        $crouchCase=$caseName.StartsWith('Crouch')
        $lowCeiling=$caseName -eq 'CrouchLowCeiling'
        $recrouch=$caseName -eq 'CrouchReenterDuringHurdle'
        foreach($row in $rows){
            $peer="$($row.Peer)/$($row.LocalId)"
            if([int]$row.Index -ne $index -or [int]$row.Active -ne 0 -or [int]$row.ActiveSpecs -ne 0 -or [int]$row.Ignored -ne 0){$failures.Add("${peer}: traversal cleanup")}
            $expectedSpecs=if($row.Peer -eq 'Authority' -or [int]$row.Owner -eq 1){1}else{0}
            if([int]$row.Specs -ne $expectedSpecs){$failures.Add("${peer}: duplicate/missing ability spec")}
            $expectedHands=if($caseName -eq 'Death'){1}else{0}
            if([int]$row.Hands -ne $expectedHands){$failures.Add("${peer}: hand-block state")}
            if($caseName -eq 'EmptyFallback'){
                if([int]$row.Owner -eq 1 -and [double]$row.MaxVz -le 200){$failures.Add("${peer}: ordinary jump did not run")}
            } elseif($lowCeiling){
                if([int]$row.SeenActive -ne 0 -or [int]$row.CeilingPresent -ne 1){$failures.Add("${peer}: low ceiling did not block traversal")}
                if([int]$row.Owner -eq 1 -and [double]$row.MaxVz -gt 50){$failures.Add("${peer}: crouched ceiling attempt unexpectedly jumped")}
            } elseif([int]$row.SeenActive -ne 1){$failures.Add("${peer}: traversal was not observed")}
            if($caseName -ne 'DestroyRespawn'){
                $distance=[Math]::Sqrt([Math]::Pow(([double]$row.X-[double]$authority.X),2)+[Math]::Pow(([double]$row.Y-[double]$authority.Y),2)+[Math]::Pow(([double]$row.Z-[double]$authority.Z),2))
                if($distance -ge 15){$failures.Add("${peer}: final position differs by $distance cm")}
            }
            if($crouchCase){
                if([int]$row.CrouchedBeforeJump -ne 1){$failures.Add("${peer}: crouched starting pose was not observed")}
                $expectedCrouch=if($lowCeiling -or $recrouch){1}else{0}
                if([int]$row.Crouched -ne $expectedCrouch){$failures.Add("${peer}: final crouch state does not follow current toggle intent")}
                if(-not $lowCeiling -and [int]$row.StandingActive -ne 1){$failures.Add("${peer}: standing traversal capsule was not observed")}
                if($row.Peer -eq 'Authority' -or [int]$row.Owner -eq 1){
                    if([int]$row.WantsCrouch -ne $expectedCrouch){$failures.Add("${peer}: crouch intent was changed or not replicated")}
                }
                if([int]$row.Owner -eq 1){
                    if([int]$row.JumpInjected -ne 1){$failures.Add("${peer}: actual jump input was not injected")}
                    if($recrouch -and [int]$row.ToggledOffDuringAction -ne 1){$failures.Add("${peer}: crouch was not pressed again during traversal")}
                }
            }
        }
        if($caseName -eq 'CrouchKnockback' -and [int]$authority.InterruptedActive -ne 1){$failures.Add('Knockback was not applied during active traversal')}
        $results+= [pscustomobject]@{Case=$file.BaseName;Passed=($failures.Count -eq 0);Peers=$rows.Count;Failures=@($failures)}
    }
    $passed=$results.Count -eq $expectedCases.Count -and @($results|Where-Object Passed -eq $false).Count -eq 0
    @{Passed=$passed;Cases=$results;Processes=@($owned|ForEach-Object Id);LatencyMs=100;PacketLossPct=2}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $folder 'Summary.json')
    $results|Format-Table -AutoSize
    if(-not $passed){throw "A separate-process check failed; inspect $folder"}
} finally {
    foreach($process in $owned){
        if(-not $process.HasExited -and -not $process.WaitForExit(5000)){Stop-Process -Id $process.Id}
        $process.Dispose()
    }
}
