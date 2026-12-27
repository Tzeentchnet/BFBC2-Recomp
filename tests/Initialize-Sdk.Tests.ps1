$initializer = Join-Path (Split-Path -Parent $PSScriptRoot) "scripts\Initialize-Sdk.ps1"
$syntaxTree = [System.Management.Automation.Language.Parser]::ParseFile(
    $initializer, [ref]$null, [ref]$null)
$functions = $syntaxTree.FindAll({
        $args[0] -is [System.Management.Automation.Language.FunctionDefinitionAst]
    }, $false)
foreach ($function in $functions) {
    . ([scriptblock]::Create($function.Extent.Text))
}

Describe "Initialize-Sdk" {
    BeforeEach {
        $script:sdk = Join-Path $TestDrive ([guid]::NewGuid().ToString("N"))
        $script:source = Join-Path $script:sdk "source.txt"
        $script:patches = @(1..3 | ForEach-Object { "$($script:sdk)-$_.patch" })
        & git init --quiet $script:sdk
        & git -C $script:sdk config core.autocrlf false
        [System.IO.File]::WriteAllText($script:source, "first`nsecond`nthird`n")
        & git -C $script:sdk add source.txt
        & git -C $script:sdk -c user.name=test -c user.email=test@example.invalid `
            commit --quiet --message base

        # The second patch changes the line that the first one added, so the
        # first can no longer be checked alone. The third adds a file.
        [System.IO.File]::WriteAllText($script:patches[0],
            "--- a/source.txt`n+++ b/source.txt`n@@ -1,3 +1,3 @@`n first`n-second`n+patched`n third`n")
        [System.IO.File]::WriteAllText($script:patches[1],
            "--- a/source.txt`n+++ b/source.txt`n@@ -1,3 +1,3 @@`n first`n-patched`n+patched again`n third`n")
        [System.IO.File]::WriteAllText($script:patches[2],
            "--- /dev/null`n+++ b/added.txt`n@@ -0,0 +1 @@`n+added`n")

        function Add-Patches([int]$Count) {
            for ($i = 0; $i -lt $Count; $i++) {
                & git -C $script:sdk apply $script:patches[$i]
            }
        }
        function Get-Count {
            Get-AppliedPatchCount -Repository $script:sdk -PatchPaths $script:patches
        }
    }

    It "counts <Count> applied patches" -TestCases @(
        @{ Count = 0 }, @{ Count = 1 }, @{ Count = 2 }, @{ Count = 3 }
    ) {
        param($Count)

        Add-Patches $Count
        Get-Count | Should Be $Count
    }

    It "needs the whole series to recognize a patch that a later one changed" {
        Add-Patches 3
        { Apply-GitPatch $script:sdk $script:patches[0] "First" } |
            Should Throw "First patch does not apply cleanly."
        Get-Count | Should Be 3
    }

    It "ignores files that no patch changes" {
        Add-Patches 2
        [System.IO.File]::WriteAllText((Join-Path $script:sdk "notes.txt"), "mine")
        Get-Count | Should Be 2
    }

    It "matches no step after a local edit in a patched file" {
        Add-Patches 3
        [System.IO.File]::AppendAllText($script:source, "mine`n")
        Get-Count | Should Be -1
    }

    It "leaves the index and the environment alone" {
        Add-Patches 3
        Get-Count | Out-Null
        @(& git -C $script:sdk diff --cached --name-only).Count | Should Be 0
        Test-Path Env:\GIT_INDEX_FILE | Should Be $false
    }

    It "restores a checkout without files" {
        Remove-Item -LiteralPath $script:source
        Restore-EmptyCheckout -Path $script:sdk 2>$null
        [System.IO.File]::ReadAllText($script:source) | Should Be "first`nsecond`nthird`n"
    }

    It "does not touch a checkout that has files" {
        [System.IO.File]::WriteAllText($script:source, "mine")
        Restore-EmptyCheckout -Path $script:sdk
        [System.IO.File]::ReadAllText($script:source) | Should Be "mine"
    }
}
