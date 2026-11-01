$launcher = Join-Path (Split-Path -Parent $PSScriptRoot) "scripts\Start-GameplayTest.ps1"

Describe "Start-GameplayTest" {
    BeforeEach {
        $script:fixtureRoot = Join-Path $TestDrive ([guid]::NewGuid().ToString("N"))
        $script:gameRoot = Join-Path $script:fixtureRoot "game data"
        $script:executable = Join-Path $script:fixtureRoot "fake game.exe"
        $script:sourceSettings = Join-Path $script:gameRoot "XenonGameSettings.cfg"
        New-Item -ItemType Directory -Path $script:gameRoot -Force | Out-Null
        foreach ($path in @(
            (Join-Path $script:gameRoot "Default.xex"),
            (Join-Path $script:gameRoot "Game.xex"),
            $script:executable
        )) {
            [System.IO.File]::WriteAllBytes($path, [byte[]]@(1))
        }

        $latin1 = [System.Text.Encoding]::GetEncoding(28591)
        $bom = $latin1.GetString([byte[]](0xEF, 0xBB, 0xBF))
        $original = $bom + "Client.LoadMenu true`r`n" +
            "Server.Level Levels/SP_03`r`nClient.Level Levels/SP_03`r`n" +
            "# Keep unrelated settings`r`nTest.Value caf$([char]0xE9)`r`n"
        $script:originalBytes = $latin1.GetBytes($original)
        [System.IO.File]::WriteAllBytes($script:sourceSettings, $script:originalBytes)

        $global:bfbc2LauncherTest = [pscustomobject]@{
            LaunchArguments = @()
            SettingsDirectory = $null
            SnapshotBytes = $null
            LaunchFailure = $false
            Timeout = $false
            ProcessExitCode = 0
            AlterSnapshot = $false
            Process = $null
        }
        $global:bfbc2LauncherTest.Process = [pscustomobject]@{
            Id = 123456
            HasExited = $false
            ExitCode = 0
        }
        $global:bfbc2LauncherTest.Process | Add-Member -MemberType ScriptMethod -Name Refresh -Value {}
        $global:bfbc2LauncherTest.Process | Add-Member -MemberType ScriptMethod -Name WaitForExit -Value {
            param([int]$milliseconds = -1)
            if ($global:bfbc2LauncherTest.AlterSnapshot) {
                [System.IO.File]::AppendAllText(
                    (Join-Path $global:bfbc2LauncherTest.SettingsDirectory "XenonGameSettings.cfg"),
                    "changed by process"
                )
                $global:bfbc2LauncherTest.AlterSnapshot = $false
            }
            if ($global:bfbc2LauncherTest.Timeout -and $milliseconds -ge 0) {
                return $false
            }
            $this.HasExited = $true
            $this.ExitCode = $global:bfbc2LauncherTest.ProcessExitCode
            return $true
        }

        Mock Start-Process {
            param($FilePath, $WorkingDirectory, $ArgumentList, $RedirectStandardOutput,
                  $RedirectStandardError, $PassThru)
            $global:bfbc2LauncherTest.LaunchArguments = @($ArgumentList)
            $settingsArgument = @($ArgumentList | Where-Object {
                $_ -like "--gameplay_test_settings_root=*"
            })[0]
            $global:bfbc2LauncherTest.SettingsDirectory = $settingsArgument.Substring(
                "--gameplay_test_settings_root=".Length
            ).Trim('"')
            $global:bfbc2LauncherTest.SnapshotBytes = [System.IO.File]::ReadAllBytes(
                (Join-Path $global:bfbc2LauncherTest.SettingsDirectory "XenonGameSettings.cfg")
            )
            if ($global:bfbc2LauncherTest.LaunchFailure) {
                throw "mock launch failure"
            }
            return $global:bfbc2LauncherTest.Process
        }
        Mock Stop-Process {
            param($Id)
            if ($Id -ne $global:bfbc2LauncherTest.Process.Id) {
                throw "Unexpected process ID: $Id"
            }
            $global:bfbc2LauncherTest.Process.HasExited = $true
        }
    }

    AfterEach {
        if ($global:bfbc2LauncherTest.SettingsDirectory) {
            $settingsPath = Join-Path $global:bfbc2LauncherTest.SettingsDirectory "XenonGameSettings.cfg"
            if (Test-Path -LiteralPath $settingsPath -PathType Leaf) {
                Remove-Item -LiteralPath $settingsPath -Force
            }
            if (Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory -PathType Container) {
                [System.IO.Directory]::Delete($global:bfbc2LauncherTest.SettingsDirectory)
            }
        }
        Remove-Variable -Scope Global -Name bfbc2LauncherTest
    }

    It "preserves user settings and launches windowed with one-shot intro skipping" {
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_02 -DisableMnkMode -TraceIntro

        [Convert]::ToBase64String([System.IO.File]::ReadAllBytes($script:sourceSettings)) |
            Should Be ([Convert]::ToBase64String($script:originalBytes))
        $snapshot = [System.Text.Encoding]::GetEncoding(28591).GetString($global:bfbc2LauncherTest.SnapshotBytes)
        $snapshot.StartsWith([System.Text.Encoding]::GetEncoding(28591).GetString(
            [byte[]](0xEF, 0xBB, 0xBF)
        )) | Should Be $true
        $snapshot | Should Match "Test\.Value caf$([char]0xE9)"
        $snapshot | Should Match "Client\.LoadMenu false"
        $snapshot | Should Match "Server\.Level Levels/SP_02"
        $snapshot | Should Match "Client\.Level Levels/SP_02"
        $snapshot | Should Not Match "Levels/SP_03"
        $snapshot | Should Not Match "DisableMovies|DisableCutscenes"
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-fullscreen") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--auto_skip_mission_intro=true") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--campaign_level=SP_02") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-mnk_mode") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-ppc_scalar_flush_denormals") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--gameplay_intro_trace=true") | Should Be $true
        Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory | Should Be $false
    }

    It "warns when scalar denormal flushing is explicitly enabled" {
        Mock Write-Warning {}
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_02 -FlushScalarDenormals

        ($global:bfbc2LauncherTest.LaunchArguments -contains "--ppc_scalar_flush_denormals=true") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-ppc_scalar_flush_denormals") | Should Be $false
        Assert-MockCalled Write-Warning -Times 1 -Exactly -ParameterFilter {
            $Message -match "known to break mission-2 squad navigation"
        }
    }

    It "can sample friendly positions without enabling the order probes" {
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_02 -TraceFriendlyPositions

        ($global:bfbc2LauncherTest.LaunchArguments -contains "--friendly_position_trace=true") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--friendly_order_trace=true") | Should Be $false
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-friendly_order_trace") | Should Be $true
    }

    It "preserves full order tracing when both friendly trace switches are used" {
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_02 -TraceFriendlyOrders -TraceFriendlyPositions

        ($global:bfbc2LauncherTest.LaunchArguments -contains "--friendly_order_trace=true") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--friendly_position_trace=true") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-friendly_order_trace") | Should Be $false
    }

    It "can preserve the intro and create settings when none exist" {
        Remove-Item -LiteralPath $script:sourceSettings
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_01 -KeepIntro

        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-auto_skip_mission_intro") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--auto_skip_mission_intro=true") | Should Be $false
        Test-Path -LiteralPath $script:sourceSettings | Should Be $false
        Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory | Should Be $false
    }

    It "warns and preserves the intro for an unsupported level" {
        Mock Write-Warning {}
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
            -Level SP_01

        ($global:bfbc2LauncherTest.LaunchArguments -contains "--no-auto_skip_mission_intro") | Should Be $true
        ($global:bfbc2LauncherTest.LaunchArguments -contains "--auto_skip_mission_intro=true") | Should Be $false
        Assert-MockCalled Write-Warning -Times 1 -Exactly -ParameterFilter {
            $Message -match "only verified for SP_02"
        }
    }

    It "rejects a settings file containing null bytes before launching" {
        [System.IO.File]::WriteAllBytes($script:sourceSettings, [byte[]](65, 0, 66))
        { & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable } |
            Should Throw "contains null bytes"
        $global:bfbc2LauncherTest.LaunchArguments.Count | Should Be 0
        [Convert]::ToBase64String([System.IO.File]::ReadAllBytes($script:sourceSettings)) |
            Should Be ([Convert]::ToBase64String([byte[]](65, 0, 66)))
    }

    It "cleans its settings snapshot when process creation fails" {
        $global:bfbc2LauncherTest.LaunchFailure = $true
        { & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable } |
            Should Throw "mock launch failure"
        Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory | Should Be $false
        [Convert]::ToBase64String([System.IO.File]::ReadAllBytes($script:sourceSettings)) |
            Should Be ([Convert]::ToBase64String($script:originalBytes))
    }

    It "leaves a modified snapshot in place for inspection" {
        $global:bfbc2LauncherTest.AlterSnapshot = $true
        & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable
        Test-Path -LiteralPath (Join-Path $global:bfbc2LauncherTest.SettingsDirectory "XenonGameSettings.cfg") |
            Should Be $true
    }

    It "terminates only the launched process on timeout and cleans up" {
        $global:bfbc2LauncherTest.Timeout = $true
        { & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable `
              -TimeoutSeconds 1 } | Should Throw "timed out"
        Assert-MockCalled Stop-Process -Times 1 -Exactly
        Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory | Should Be $false
    }

    It "reports a nonzero process exit and cleans up" {
        $global:bfbc2LauncherTest.ProcessExitCode = 1
        { & $launcher -GameDataRoot $script:gameRoot -ExecutablePath $script:executable } |
            Should Throw "code 1"
        Test-Path -LiteralPath $global:bfbc2LauncherTest.SettingsDirectory | Should Be $false
    }
}
