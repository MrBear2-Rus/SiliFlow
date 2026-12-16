[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$OutputDirectory,
    [string]$VisualStudioRoot
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $VisualStudioRoot) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioRoot = & $vswhere -latest -version '[18.0,19.0)' -products '*' -requires Microsoft.Component.MSBuild -property installationPath
}
if (-not $VisualStudioRoot) { throw 'Set -VisualStudioRoot to the VS 2026 installation directory.' }
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw "Choose a new output directory to preserve previous results: $out" }
New-Item -ItemType Directory -Path $out | Out-Null
$msbuild = Join-Path $VisualStudioRoot 'MSBuild\Current\Bin\amd64\MSBuild.exe'
$tool = Get-ChildItem "$VisualStudioRoot\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1
$previousPath = $env:PATH
$env:PATH = "$($tool.FullName)\bin\Hostx64\x64;$out\app;$previousPath"
try {
    $flags = @('/m', '/p:Configuration=Debug', '/p:Platform=x64', '/p:LinkIncremental=false', '/nologo', '/v:minimal')
    $appArgs = @("$root\SiliFlow.sln", '/t:Rebuild', "/p:OutDir=$out\app\", "/p:IntDir=$out\app-obj\") + $flags
    $checksArgs = $null
    $build = $null
    $self = $null
    $startup = $null
    $checksBuild = $null
    $checks = $null
    $roundtrip = "$out\figures-roundtrip.sfproj"
    $sample = Join-Path $PSScriptRoot 'fixtures\half-adder.sfproj'
    $testArgs = @($roundtrip, $sample, (Join-Path $root 'examples'))
    try {
        & $msbuild @appArgs *> "$out\app-build.log"
        $build = $LASTEXITCODE
        if ($build -ne 0) { throw "Application build failed. See $out\app-build.log." }

        $p = Start-Process "$out\app\main.exe" --selfcheck -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$out\selfcheck.stdout.log" -RedirectStandardError "$out\selfcheck.stderr.log"
        $self = $p.ExitCode

        # The GUI executable is a Windows subsystem binary: Start-Process -PassThru does not
        # expose its exit code under PowerShell 5.1, which would report a passing smoke test
        # as a failure. Use the .NET process API so the real exit code is available.
        $smokeInfo = New-Object System.Diagnostics.ProcessStartInfo
        $smokeInfo.FileName = "$out\app\main.exe"
        $smokeInfo.Arguments = '--startup-smoke'
        $smokeInfo.UseShellExecute = $false
        $smokeInfo.RedirectStandardOutput = $true
        $smokeInfo.RedirectStandardError = $true
        $smokeInfo.CreateNoWindow = $true
        $smoke = New-Object System.Diagnostics.Process
        $smoke.StartInfo = $smokeInfo
        $null = $smoke.Start()
        if (!$smoke.WaitForExit(15000)) {
            $smoke.Kill()
            throw 'Window startup smoke check timed out.'
        }
        [IO.File]::WriteAllText("$out\startup.stdout.log", $smoke.StandardOutput.ReadToEnd())
        [IO.File]::WriteAllText("$out\startup.stderr.log", $smoke.StandardError.ReadToEnd())
        $startup = $smoke.ExitCode

        # Derive compiler flags and wxWidgets links from the app project. Reuse the
        # exact application objects from this build except its GUI entry point.
        $project = [IO.File]::ReadAllText("$root\main\main.vcxproj")
        $project = $project -replace '(?m)^\s*<Cl(?:Compile|Include) Include="[^"]+" />\r?$', ''
        $escape = { param($path) [Security.SecurityElement]::Escape($path) }
        $sourceRoot = & $escape "$root\main"
        $project = $project.Replace('Project="GlobalConfig.props"', 'Project="' + $sourceRoot + '\GlobalConfig.props"')
        $project = $project.Replace('<SubSystem>Windows</SubSystem>', '<SubSystem>Console</SubSystem>')
        $include = '<AdditionalIncludeDirectories>' + $sourceRoot + ';%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>'
        $project = $project.Replace('<ClCompile>', '<ClCompile>' + $include)
        $objects = @(Get-ChildItem "$out\app-obj" -Filter '*.obj' -File | Where-Object Name -ne 'cMain.obj')
        if ($objects.Count -eq 0) { throw 'The application build produced no reusable objects.' }
        $dependencies = & $escape (($objects.FullName -join ';') + ';')
        $project = $project.Replace('<AdditionalDependencies>', "<AdditionalDependencies>$dependencies")
        $source = & $escape (Join-Path $PSScriptRoot 'editor-checks.cpp')
        $project = $project.Replace('</Project>', '<ItemGroup><ClCompile Include="' + $source + '" /></ItemGroup></Project>')
        $projectFile = "$out\editor-checks.vcxproj"
        [IO.File]::WriteAllText($projectFile, $project)
        $checksArgs = @($projectFile, '/t:Build', '/p:TargetName=editor-checks', "/p:SolutionDir=$root\",
            "/p:OutDir=$out\checks\", "/p:IntDir=$out\check-obj\") + $flags
        & $msbuild @checksArgs *> "$out\checks-build.log"
        $checksBuild = $LASTEXITCODE
        if ($checksBuild -ne 0) { throw "Regression build failed. See $out\checks-build.log." }

        # The regression binary deliberately triggers save/export failures (AS09, TT09, TT10)
        # and those warnings go to stderr. PowerShell 5.1 turns native stderr into error
        # records, which the script-wide Stop preference would treat as a crash even when
        # every case passed. Relax it for this one call; warnings still land in the log.
        $previousPreference = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        & "$out\checks\editor-checks.exe" @testArgs 2> "$out\checks.stderr.log" | Set-Content "$out\results.csv" -Encoding utf8
        $ErrorActionPreference = $previousPreference
        $checks = $LASTEXITCODE
        if ($self -ne 0 -or $checks -ne 0 -or $startup -ne 0) { throw "A test failed. See $out." }
    } finally {
        [ordered]@{head=(git -C $root rev-parse HEAD); worktree=@(git -C $root status --short);
            time=(Get-Date -Format o); os=[Environment]::OSVersion.VersionString; msvc=$tool.Name; msbuild=$msbuild;
            appArgs=$appArgs; checksArgs=$checksArgs; testArgs=$testArgs;
            buildExit=$build; selfcheckExit=$self; startupExit=$startup; regressionBuildExit=$checksBuild; regressionExit=$checks} |
            ConvertTo-Json | Set-Content "$out\run.json" -Encoding utf8
    }
} finally {
    $env:PATH = $previousPath
}
