# Estimates the SFU bandwidth and UDP port budget. No traffic is sent.
[CmdletBinding()]
param(
    [ValidateRange(1,1000000)] [double]$LinkMbps = 1000,
    [ValidateRange(200,8000)] [int]$VideoKbps = 1200,
    [ValidateRange(0,100000)] [int]$Calls = 0,
    [ValidateRange(0,100000)] [int[]]$Meetings = @(0),
    [ValidateRange(0,100000)] [int]$Viewers = 0,
    [switch]$MulticastVideo,
    [ValidateRange(1,65535)] [int]$PeerPorts = 101,
    [ValidateRange(0,90)] [int]$ReservePercent = 30,
    [ValidateRange(0,100)] [int]$OverheadPercent = 15
)
$audioKbps = if ($VideoKbps -ge 3200) {48} elseif ($VideoKbps -ge 1800) {32} elseif ($VideoKbps -ge 800) {24} else {16}
$stream = ($VideoKbps + $audioKbps) * (1 + $OverheadPercent / 100.0) / 1000
$budget = $LinkMbps * (1 - $ReservePercent / 100.0)
$streams = [math]::Floor($budget / $stream)
$inbound = 2.0 * $Calls
$outbound = $inbound + $Viewers
$peers = $outbound
# In the all-confirmed case, each publisher needs one egress video copy.
# Keep audio unicast and retain every WebRTC endpoint for fallback.
$groupVideoCopies = $inbound + [int]($Viewers -gt 0)
foreach ($size in $Meetings) {
    if ($size -eq 1) { throw 'A meeting needs two or more participants.' }
    $inbound += $size
    $outbound += [double]$size * ($size - 1)
    $peers += $size
    $groupVideoCopies += $size
}
$capacity = [Math]::Min([double]$PeerPorts,$streams)
$meeting = [Math]::Min([double]$PeerPorts,[Math]::Floor((1 + [Math]::Sqrt(1 + 4 * $streams)) / 2))
$video = $VideoKbps * (1 + $OverheadPercent / 100.0) / 1000
$audio = $stream - $video
$egress = $outbound * $stream
$viewersOnly = $capacity
if ($MulticastVideo) {
    $egress = $groupVideoCopies * $video + $outbound * $audio
    $viewersOnly = [Math]::Max(0,[Math]::Min([double]$PeerPorts,[Math]::Floor(($budget - $video) / $audio)))
    $root = ([Math]::Sqrt([Math]::Pow($video - $audio,2) + 4*$audio*$budget) - ($video - $audio)) / (2*$audio)
    $meeting = [Math]::Min($capacity,[Math]::Floor($root))
}
[PSCustomObject]@{
    VideoRoute = if ($MulticastVideo) {'All receivers confirmed'} else {'WebRTC'}
    LinkMbps = $LinkMbps
    BudgetMbps = [math]::Round($budget,2)
    StreamMbps = [math]::Round($stream,4)
    CallsOnly = [math]::Floor($capacity / 2)
    SingleMeetingOnly = if ($meeting -lt 2) {0} else {$meeting}
    ChannelViewersOnly = $viewersOnly
    RequestedPeers = $peers
    RequestedIngressMbps = [math]::Round($inbound * $stream,2)
    RequestedEgressMbps = [math]::Round($egress,2)
    FallbackEgressMbps = [math]::Round($outbound * $stream,2)
    WithinEstimate = ($peers -le $PeerPorts -and $egress -le $budget -and $inbound -le $streams)
}
