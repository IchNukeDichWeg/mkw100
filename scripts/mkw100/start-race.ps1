# Starts one race straight away, without the menus: a window to pick everything, or the same as options.
#
#   Start-Race.cmd                      opens the window
#   Start-Race.cmd -Track "Rainbow Road" -Character "Dry Bowser" -Vehicle "Piranha Prowler" -Racers 1024 -Record
#   Start-Race.cmd -Racers 1024 -Chaos "size:50,cc:400"    small karts at 400cc
#   Start-Race.cmd -List                every track, character, vehicle and chaos option with its name
#
# It only puts the options of the game together (docs/mkw100/race-studio.md) and starts it. Nothing is saved
# in the game's settings; the window remembers its own choices in UserData\race-studio.json.
param(
    [string]$Track, [string]$Character, [string]$Vehicle,
    [int]$Racers = 0, [int]$Laps = 0, [string]$Start = '',        # Start: a place, 'last' or 'first'
    [ValidateSet('', 'you', 'computer')][string]$Driver = '',
    [ValidateSet('', 'varied', 'standard')][string]$Rivals = '',
    [string]$Chaos = '',                                              # name:number,... (-List shows them)
    [switch]$Record, [switch]$List, [switch]$ShowCommand, [string]$Game = ''
)
$ErrorActionPreference = 'Stop'
trap { Write-Host $_.Exception.Message; exit 1 }  # a sentence, not a script error
$repo = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))

$tracks = 'Mario Circuit', 'Moo Moo Meadows', 'Mushroom Gorge', 'Grumble Volcano', "Toad's Factory", 'Coconut Mall', 'DK Summit',
    "Wario's Gold Mine", 'Luigi Circuit', 'Daisy Circuit', 'Moonview Highway', 'Maple Treeway', "Bowser's Castle", 'Rainbow Road',
    'Dry Dry Ruins', 'Koopa Cape', 'GCN Peach Beach', 'GCN Mario Circuit', 'GCN Waluigi Stadium', 'GCN DK Mountain', 'DS Yoshi Falls',
    'DS Desert Hills', 'DS Peach Gardens', 'DS Delfino Square', 'SNES Mario Circuit 3', 'SNES Ghost Valley 2', 'N64 Mario Raceway',
    'N64 Sherbet Land', "N64 Bowser's Castle", "N64 DK's Jungle Parkway", 'GBA Bowser Castle 3', 'GBA Shy Guy Beach'
$characters = 'Mario', 'Baby Peach', 'Waluigi', 'Bowser', 'Baby Daisy', 'Dry Bones', 'Baby Mario', 'Luigi', 'Toad', 'Donkey Kong', 'Yoshi',
    'Wario', 'Baby Luigi', 'Toadette', 'Koopa Troopa', 'Daisy', 'Peach', 'Birdo', 'Diddy Kong', 'King Boo', 'Bowser Jr.', 'Dry Bowser',
    'Funky Kong', 'Rosalina'
$weights = 1, 0, 2, 2, 0, 0, 0, 1, 0, 2, 1, 2, 0, 0, 0, 1, 1, 1, 1, 2, 1, 2, 2, 2          # 0 small, 1 medium, 2 large
$vehicles = 'Standard Kart S', 'Standard Kart M', 'Standard Kart L', 'Booster Seat', 'Classic Dragster', 'Offroader', 'Mini Beast', 'Wild Wing',
    'Flame Flyer', 'Cheep Charger', 'Super Blooper', 'Piranha Prowler', 'Tiny Titan', 'Daytripper', 'Jetsetter', 'Blue Falcon', 'Sprinter',
    'Honeycoupe', 'Standard Bike S', 'Standard Bike M', 'Standard Bike L', 'Bullet Bike', 'Mach Bike', 'Flame Runner', 'Bit Bike', 'Sugarscoot',
    'Wario Bike', 'Quacker', 'Zip Zip', 'Shooting Star', 'Magikruiser', 'Sneakster', 'Spear', 'Jet Bubble', 'Dolphin Dasher', 'Phantom'
$classes = 'small', 'medium', 'large'
# The chaos options as in runtime/src/hle/chaos.cpp: name, lowest, highest, normal, what the window calls it, and names for the numbers from the lowest on.
$items = 'Completely random', 'As usual', 'Only Green Shells', 'Only Red Shells', 'Only Bananas', 'Only Fake Item Boxes', 'Only Mushrooms', 'Only Triple Mushrooms',
    'Only Bob-ombs', 'Only Spiny Shells', 'Only Lightning', 'Only Stars', 'Only Golden Mushrooms', 'Only Mega Mushrooms', 'Only Bloopers', 'Only POW Blocks',
    'Only Thunder Clouds', 'Only Bullet Bills', 'Only Triple Green Shells', 'Only Triple Red Shells', 'Only Triple Bananas'
$options = @(
    @('cc', 0, 9999, 0, 'Engine class (0: 150cc)'), @('size', 5, 1000, 100, 'Size of the karts %'), @('my_size', 0, 1000, 0, 'Your size % (0: same)'),
    @('size_mix', 0, 1, 0, 'Every kart another size'), @('size_wave', 0, 60, 0, 'Grow and shrink, seconds'), @('gravity', 5, 1000, 100, 'Gravity %'),
    @('weight', 1, 1000, 100, 'Weight %'), @('handling', 10, 500, 100, 'Handling %'), @('acceleration', 5, 1000, 100, 'Acceleration %'),
    @('grip', 5, 200, 100, 'Grip in turns %'), @('off_road', 0, 1, 1, 'Off-road slows karts down'), @('item', -2, 18, -1, 'Item boxes', $items),
    @('everyone', 0, 3, 0, 'Everybody starts with', @('Nothing', 'A star', 'A Mega Mushroom', 'A Bullet Bill')),
    @('everyone_again', 0, 120, 0, '... again every, seconds'), @('item_rain', 0, 60, 0, 'Item rain, a second'),
    @('random_hits', 0, 1, 0, 'Every hit does something else'), @('go', 0, 1, 0, 'You never stop accelerating'))

# The one entry that is meant: the exact name, else the only one holding the text.
function Find-Entry([string[]]$names, [string]$text, [string]$what) {
    $key = { param($s) ($s -replace "[^A-Za-z0-9]", '').ToLowerInvariant() }
    $want = & $key $text
    $exact = @(0..($names.Count - 1) | Where-Object { (& $key $names[$_]) -eq $want })
    if ($exact.Count -eq 1) { return $exact[0] }
    $some = @(0..($names.Count - 1) | Where-Object { $want -and (& $key $names[$_]).Contains($want) })
    if ($some.Count -eq 1) { return $some[0] }
    if ($some.Count) { throw "$what '$text' could be: $(($some | ForEach-Object { $names[$_] }) -join ', ')" }
    throw "No $what '$text'. Start-Race.cmd -List shows them all."
}

if ($List) {
    'Tracks:'; $tracks | ForEach-Object { "  $_" }
    'Characters and their vehicles:'
    foreach ($w in 0..2) {
        "  $($classes[$w]): " + ((0..23 | Where-Object { $weights[$_] -eq $w } | ForEach-Object { $characters[$_] }) -join ', ')
        "    drive: " + ((0..35 | Where-Object { $_ % 3 -eq $w } | ForEach-Object { $vehicles[$_] }) -join ', ')
    }
    'Chaos options (-Chaos "name:number,..."):'
    foreach ($o in $options) {
        "  $($o[0]): $($o[1]) to $($o[2]), normal $($o[3]). $($o[4])"
        if ($o.Count -gt 5) { "    " + ((0..($o[5].Count - 1) | ForEach-Object { "$($_ + $o[1]) $($o[5][$_])" }) -join ', ') }
    }
    exit 0
}

if (!$Game) { $Game = Join-Path $repo 'play\WiiCompiled.exe' }
if (!(Test-Path $Game)) { Write-Host "The game is not there: $Game`nRun Install-MKW100.cmd first."; exit 1 }
$stage = Split-Path -Parent (Resolve-Path $Game)
$memory = Join-Path $stage 'UserData\race-studio.json'

# What to start with: the last choices, then what the command line names.
$c = @{ track = 8; character = 22; vehicle = 23; racers = 100; laps = 3; start = 'last'; driver = 'you'; rivals = 'varied'; record = $false; chaos = '' }
$window = $PSBoundParameters.Keys.Where({ $_ -notin 'Game', 'ShowCommand' }).Count -eq 0
if ($window -and (Test-Path $memory)) {
    try { $old = Get-Content $memory -Raw | ConvertFrom-Json; foreach ($k in @($c.Keys)) { if ($null -ne $old.$k) { $c[$k] = $old.$k } } } catch {}
}
if ($Track) { $c.track = Find-Entry $tracks $Track 'track' }
if ($Character) { $c.character = Find-Entry $characters $Character 'character' }
if ($Vehicle) { $c.vehicle = Find-Entry $vehicles $Vehicle 'vehicle' }
elseif ($Character) { $c.vehicle = $weights[$c.character] }                                    # the standard kart of the size
if ($Racers) { $c.racers = $Racers }; if ($Laps) { $c.laps = $Laps }; if ($Start) { $c.start = $Start }
if ($Driver) { $c.driver = $Driver }; if ($Rivals) { $c.rivals = $Rivals }
if ($Record) { $c.record = $true }; if ($Chaos) { $c.chaos = $Chaos }

# 'size:50,cc:400' as a table; only what is not normal.
function Read-Chaos([string]$text) {
    $t = @{}
    foreach ($one in ($text -split ',' | Where-Object { $_.Trim() })) {
        $name, $number = $one.Trim() -split ':', 2; $n = 0
        $o = $options | Where-Object { $_[0] -eq $name } | Select-Object -First 1
        if (!$o) { throw "No chaos option '$name'. Start-Race.cmd -List shows them all." }
        if (![int]::TryParse("$number", [ref]$n) -or $n -lt $o[1] -or $n -gt $o[2]) { throw "Chaos option ${name}: a number from $($o[1]) to $($o[2])." }
        if ($n -ne $o[3]) { $t[$o[0]] = $n }
    }
    $t
}
function Get-Options {
    if ($c.vehicle % 3 -ne $weights[$c.character]) {
        throw "$($characters[$c.character]) is $($classes[$weights[$c.character]]) and cannot drive the $($vehicles[$c.vehicle]) ($($classes[$c.vehicle % 3]))."
    }
    if ($c.racers -lt 1 -or $c.racers -gt 10240) { throw 'Racers: 1 to 10240.' }
    if ($c.laps -lt 1 -or $c.laps -gt 99) { throw 'Laps: 1 to 99.' }
    $place = switch ("$($c.start)") { 'last' { [int]$c.racers } 'first' { 1 } default { $n = 0; if (![int]::TryParse("$($c.start)", [ref]$n)) { throw "Start: a place, 'first' or 'last'." }; $n } }
    if ($place -lt 1 -or $place -gt $c.racers) { throw "Start: 1 to $($c.racers)." }
    $o = @('--race-studio', ('--race=0x{0:X2}' -f [int]$c.track), "--race-players=$($c.racers)", "--race-laps=$($c.laps)",
           "--race-roster=$($c.rivals)", "--race-player=0:$($c.character):$($c.vehicle)", "--race-start=$place")
    if ($c.driver -eq 'computer') { $o += '--race-cpu' }
    [void](Read-Chaos $c.chaos)
    if ($c.chaos) { $o += "--chaos=$($c.chaos -replace '\s')" }
    if ($c.record) { $o += '--race-record' }
    $o
}
function Get-Command-Line {
    $t = "Start-Race.cmd -Track `"$($tracks[$c.track])`" -Character `"$($characters[$c.character])`" -Vehicle `"$($vehicles[$c.vehicle])`" -Racers $($c.racers) -Laps $($c.laps) -Start $($c.start) -Driver $($c.driver) -Rivals $($c.rivals)"
    if ($c.chaos) { $t += " -Chaos `"$($c.chaos)`"" }; if ($c.record) { $t += ' -Record' }; $t
}
function Start-Game {
    $o = Get-Options
    if ($ShowCommand) { Write-Host "$(Split-Path -Leaf $Game) $($o -join ' ')"; return }
    if ((Test-Path (Split-Path -Parent $memory))) { $c | ConvertTo-Json | Set-Content $memory -Encoding utf8 }
    [void](Start-Process $Game -WorkingDirectory $stage -ArgumentList $o)
}
if (!$window) { Start-Game; exit 0 }

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
$f = New-Object Windows.Forms.Form -Property @{ Text = 'MKW100: start a race'; ClientSize = '920,620'; FormBorderStyle = 'FixedDialog'; MaximizeBox = $false; StartPosition = 'CenterScreen'; Font = (New-Object Drawing.Font 'Segoe UI', 10) }
$script:y = 16; $script:x = 16; $script:step = 36; $script:wide = 300; $script:gap = 134
function Add-Row([string]$label, $control) {
    $f.Controls.Add((New-Object Windows.Forms.Label -Property @{ Text = $label; Location = "$script:x,$($script:y + 4)"; Size = "$($script:gap - 4),24" }))
    $control.Location = "$($script:x + $script:gap),$script:y"; $control.Width = $script:wide; $f.Controls.Add($control); $script:y += $script:step; $control
}
function New-List([string[]]$names) { $b = New-Object Windows.Forms.ComboBox -Property @{ DropDownStyle = 'DropDownList'; MaxDropDownItems = 16 }; [void]$b.Items.AddRange($names); $b }
$bTrack = Add-Row 'Track' (New-List $tracks)
$bCharacter = Add-Row 'Character' (New-List $characters)
$bVehicle = Add-Row 'Vehicle' (New-List @())
$bRacers = Add-Row 'Racers' (New-Object Windows.Forms.NumericUpDown -Property @{ Minimum = 1; Maximum = 10240; ThousandsSeparator = $true })
$bLaps = Add-Row 'Laps' (New-Object Windows.Forms.NumericUpDown -Property @{ Minimum = 1; Maximum = 99 })
$bStart = Add-Row 'You start' (New-Object Windows.Forms.ComboBox)
[void]$bStart.Items.AddRange(@('last', 'first'))                                                # or any place, typed in
$bDriver = Add-Row 'Who drives' (New-List 'You', 'The computer (you watch)')
$bRivals = Add-Row 'Other racers' (New-List 'All characters and vehicles', 'The standard twelve')
$bRecord = Add-Row '' (New-Object Windows.Forms.CheckBox -Property @{ Text = 'Record the race as a video' })
$note = New-Object Windows.Forms.Label -Property @{ Location = "16,$script:y"; Size = '438,60'; ForeColor = 'DimGray'; Font = (New-Object Drawing.Font 'Segoe UI', 9) }
$f.Controls.Add($note)
$script:x = 486; $script:y = 16; $script:step = 32; $script:wide = 210; $script:gap = 206
$bChaos = @{}
foreach ($o in $options) {
    $bChaos[$o[0]] = if ($o.Count -gt 5) { Add-Row $o[4] (New-List $o[5]) }
        elseif ($o[1] -eq 0 -and $o[2] -eq 1) { Add-Row $o[4] (New-Object Windows.Forms.CheckBox) }
        else { Add-Row $o[4] (New-Object Windows.Forms.NumericUpDown -Property @{ Minimum = $o[1]; Maximum = $o[2]; Increment = [Math]::Max(1, [int]($o[3] / 10)) }) }
}
$bChaos['cc'].Increment = 50
function Set-Chaos($table) {
    foreach ($o in $options) {
        $n = if ($table.ContainsKey($o[0])) { $table[$o[0]] } else { $o[3] }; $b = $bChaos[$o[0]]
        if ($b -is [Windows.Forms.ComboBox]) { $b.SelectedIndex = $n - $o[1] } elseif ($b -is [Windows.Forms.CheckBox]) { $b.Checked = $n -eq 1 } else { $b.Value = $n }
    }
}
$go = New-Object Windows.Forms.Button -Property @{ Text = 'Start'; Location = '782,574'; Size = '120,34' }
$copy = New-Object Windows.Forms.Button -Property @{ Text = 'Copy as command'; Location = '16,574'; Size = '150,34' }
$calm = New-Object Windows.Forms.Button -Property @{ Text = 'No chaos'; Location = '486,574'; Size = '120,34' }
$f.Controls.AddRange(@($go, $copy, $calm)); $f.AcceptButton = $go

function Set-Vehicles([int]$pick) {
    $w = $weights[$bCharacter.SelectedIndex]; $script:shown = @(0..35 | Where-Object { $_ % 3 -eq $w })
    $bVehicle.Items.Clear(); $script:shown | ForEach-Object { [void]$bVehicle.Items.Add($vehicles[$_]) }
    $at = [array]::IndexOf($script:shown, $pick); $bVehicle.SelectedIndex = [Math]::Max($at, 0)
}
function Set-Note {
    $n = [int]$bRacers.Value
    $note.Text = if ($n -gt 4096) { 'More than 4096 racers: a race takes hours on most PCs and needs a lot of memory. A recorded video still runs at full speed.' }
        elseif ($n -gt 255) { 'More than 255 racers: the race runs in slow motion on most PCs. A recorded video still runs at full speed.' } else { '' }
}
function Read-Window {
    $c.track = $bTrack.SelectedIndex; $c.character = $bCharacter.SelectedIndex; $c.vehicle = $script:shown[$bVehicle.SelectedIndex]
    $c.racers = [int]$bRacers.Value; $c.laps = [int]$bLaps.Value; $c.start = $bStart.Text.Trim().ToLowerInvariant()
    $c.driver = ('you', 'computer')[$bDriver.SelectedIndex]; $c.rivals = ('varied', 'standard')[$bRivals.SelectedIndex]
    $c.record = $bRecord.Checked
    $c.chaos = ($options | ForEach-Object {
        $b = $bChaos[$_[0]]; $n = if ($b -is [Windows.Forms.ComboBox]) { $b.SelectedIndex + $_[1] } elseif ($b -is [Windows.Forms.CheckBox]) { [int]$b.Checked } else { [int]$b.Value }
        if ($n -ne $_[3]) { "$($_[0]):$n" }
    }) -join ','
}
$bTrack.SelectedIndex = $c.track; $bCharacter.SelectedIndex = $c.character; Set-Vehicles $c.vehicle
$bRacers.Value = [Math]::Min([Math]::Max([int]$c.racers, 1), 10240); $bLaps.Value = [Math]::Min([Math]::Max([int]$c.laps, 1), 99); $bStart.Text = "$($c.start)"
$bDriver.SelectedIndex = [int]($c.driver -eq 'computer'); $bRivals.SelectedIndex = [int]($c.rivals -eq 'standard'); $bRecord.Checked = $c.record; Set-Note
try { Set-Chaos (Read-Chaos $c.chaos) } catch { Set-Chaos @{} }
$bCharacter.add_SelectedIndexChanged({ Set-Vehicles $script:shown[$bVehicle.SelectedIndex] })
$bRacers.add_ValueChanged({ Set-Note })
$calm.add_Click({ Set-Chaos @{} })
$go.add_Click({ Read-Window; try { Start-Game; $f.Close() } catch { [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'MKW100') } })
$copy.add_Click({ Read-Window; try { [void](Get-Options); [Windows.Forms.Clipboard]::SetText((Get-Command-Line)); $note.Text = 'Copied. Paste it into a command window in the MKW100 folder.' } catch { [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'MKW100') } })
if ($env:MKW100_STUDIO_PICTURE) {  # tests: a picture of the window instead of the window
    $f.StartPosition = 'Manual'; $f.Location = '-3000,-3000'; $f.Show(); $b = New-Object Drawing.Bitmap $f.Width, $f.Height; $f.DrawToBitmap($b, (New-Object Drawing.Rectangle 0, 0, $f.Width, $f.Height)); $b.Save($env:MKW100_STUDIO_PICTURE); $f.Close(); exit 0
}
[void]$f.ShowDialog()
