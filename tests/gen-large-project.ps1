<#
.SYNOPSIS
    生成大工程压测样例（默认 1000 元件 / 2000 导线）。

.DESCRIPTION
    布局是两个网格：左边 $Inputs 个输入端口、右边 $Outputs 个输出端口，每个输入向
    $Fanout 个输出拉线（第 i 个输入接到 i、i+1、i+2 …）。导线数是元件数的 $Fanout 倍，
    默认 500+500 个元件、2000 根导线，用来观察平移 / 缩放时的卡顿档位。

    引脚偏移取自 examples/basic-and.sfproj 的真实几何：
      输入端口（input）的输出引脚在元件坐标 (+40, +15)
      输出端口（output）的输入引脚在元件坐标 (0,   +15)
    每根导线画成 4 个控制点的折线（起点 → 竖直段 → 水平段 → 终点），与程序自己的
    Z 形布线一致。

.EXAMPLE
    pwsh -File tests/gen-large-project.ps1 -Path D:\tmp\stress-1000.sfproj
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Path,
    [int]$Inputs = 500,
    [int]$Outputs = 500,
    [int]$Fanout = 4,
    [int]$Columns = 25,
    [int]$SpacingX = 120,
    [int]$SpacingY = 90,
    [int]$Gap = 480
)

$ErrorActionPreference = 'Stop'

if ($Inputs -lt 1 -or $Outputs -lt 1 -or $Fanout -lt 1) { throw 'Inputs / Outputs / Fanout 必须 >= 1' }
if ($Columns -lt 1) { throw 'Columns 必须 >= 1' }

$PinInX = 40   # 输入端口：输出引脚相对元件左上角
$PinInY = 15
$PinOutX = 0   # 输出端口：输入引脚相对元件左上角
$PinOutY = 15

$components = New-Object System.Collections.Generic.List[object]
$wires = New-Object System.Collections.Generic.List[object]

# 输入端口：按 Columns 列网格排布
$inputPos = @{}
for ($i = 0; $i -lt $Inputs; ++$i) {
    $col = $i % $Columns
    $row = [math]::Floor($i / $Columns)
    $id = $i + 1
    $x = 80 + $col * $SpacingX
    $y = 80 + $row * $SpacingY
    $inputPos[$i] = @($x, $y)
    $components.Add(@{
        id = $id; label = "IN$id"; mirrored = $false; rotation = 0
        type = 'input'; value = ''; width = 1; x = $x; y = $y
    })
}

# 输出端口：整体右移一个 Gap，另有自己的网格
$inputRows = [math]::Ceiling($Inputs / $Columns)
$outputBaseX = 80 + $Columns * $SpacingX + $Gap
$outputPos = @{}
for ($i = 0; $i -lt $Outputs; ++$i) {
    $col = $i % $Columns
    $row = [math]::Floor($i / $Columns)
    $id = $Inputs + $i + 1
    $x = $outputBaseX + $col * $SpacingX
    $y = 80 + $row * $SpacingY
    $outputPos[$i] = @($x, $y)
    $components.Add(@{
        id = $id; label = "OUT$id"; mirrored = $false; rotation = 0
        type = 'output'; value = ''; width = 1; x = $x; y = $y
    })
}

# 导线：第 i 个输入接到 (i + k) 号输出
$wireId = 0
for ($i = 0; $i -lt $Inputs; ++$i) {
    $inId = $i + 1
    $inX = $inputPos[$i][0] + $PinInX
    $inY = $inputPos[$i][1] + $PinInY
    for ($k = 0; $k -lt $Fanout; ++$k) {
        $j = ($i + $k) % $Outputs
        $outId = $Inputs + $j + 1
        $outX = $outputPos[$j][0] + $PinOutX
        $outY = $outputPos[$j][1] + $PinOutY
        $midX = $outX - 60

        $wireId++
        $wires.Add(@{
            id = $wireId
            left = @{ comp = $inId; pin = 0; pos = @{ x = $inX; y = $inY } }
            right = @{ comp = $outId; pin = 0; pos = @{ x = $outX; y = $outY } }
            points = @(
                @{ pos = @{ x = $inX; y = $inY }; type = 0 },
                @{ pos = @{ x = $midX; y = $inY }; type = 0 },
                @{ pos = @{ x = $midX; y = $outY }; type = 0 },
                @{ pos = @{ x = $outX; y = $outY }; type = 0 }
            )
            signal = 'Z'
        })
    }
}

$project = @{
    format = 'siliFlow-project'
    lastVerilogSync = 0
    name = [System.IO.Path]::GetFileNameWithoutExtension($Path)
    top = 'main'
    version = 2
    sheets = @(
        @{
            name = 'main'
            nextCompId = $components.Count + 1
            nextWireId = $wires.Count + 1
            annotations = @()
            components = $components
            wires = $wires
        }
    )
}

$full = [System.IO.Path]::GetFullPath($Path)
$dir = [System.IO.Path]::GetDirectoryName($full)
if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }

$project | ConvertTo-Json -Depth 12 -Compress:$false | Set-Content -LiteralPath $full -Encoding UTF8

# 写完自检：数量、端点是否落在预期引脚坐标上
$check = Get-Content -LiteralPath $full -Raw -Encoding UTF8 | ConvertFrom-Json
$sheet = $check.sheets[0]
$compCount = @($sheet.components).Count
$wireCount = @($sheet.wires).Count
$pos = @{}
foreach ($c in $sheet.components) { $pos[$c.id] = @($c.x, $c.y) }

$bad = 0
$badPoints = 0
foreach ($w in $sheet.wires) {
    foreach ($end in @($w.left, $w.right)) {
        if (-not $pos.ContainsKey($end.comp)) { $bad++; continue }
        $base = $pos[$end.comp]
        $expectX = $base[0] + $(if ($end.comp -le $Inputs) { $PinInX } else { $PinOutX })
        $expectY = $base[1] + $(if ($end.comp -le $Inputs) { $PinInY } else { $PinOutY })
        if ($end.pos.x -ne $expectX -or $end.pos.y -ne $expectY) { $bad++ }
    }

    # 与 Project::ValidateProject 的规则对齐：points 至少两点，每点都要有整数 pos.x / pos.y
    # 且 type 在 0..2（Start / Corner / Branch）。ConvertTo-Json 的 -Depth 不够时这里会先炸，
    # 而不是等到打开工程才发现。
    $pts = @($w.points)
    if ($pts.Count -lt 2) { $badPoints++; continue }
    foreach ($pt in $pts) {
        $okX = ($null -ne $pt.pos) -and ($null -ne $pt.pos.x) -and ($pt.pos.x -is [int] -or $pt.pos.x -is [long])
        $okY = ($null -ne $pt.pos) -and ($null -ne $pt.pos.y) -and ($pt.pos.y -is [int] -or $pt.pos.y -is [long])
        $okT = ($null -ne $pt.type) -and ($pt.type -ge 0) -and ($pt.type -le 2)
        if (-not ($okX -and $okY -and $okT)) { $badPoints++; break }
    }
}

"已生成: $full"
"元件: $compCount  导线: $wireCount  端点坐标异常: $bad  points 异常: $badPoints"
if ($bad -ne 0) { throw "生成结果自检失败：$bad 个端点坐标不对" }
if ($badPoints -ne 0) { throw "生成结果自检失败：$badPoints 根导线的 points 不合法" }
"自检通过（端点落在引脚坐标上，points 结构符合加载校验规则）"
