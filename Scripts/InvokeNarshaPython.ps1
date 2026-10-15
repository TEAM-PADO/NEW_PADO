param(
    [Parameter(Mandatory=$true)][string]$CodeFile,
    [int]$Port=30011,
    [int]$TimeoutSeconds=30
)
$ErrorActionPreference='Stop'
# Explicit-port Narsha editor bridge for a stale daemon port cache. Verify project identity
# inside every script. This uses the same execute_python protocol as Narsha MCP.
$socket=[Net.WebSockets.ClientWebSocket]::new()
$cancel=[Threading.CancellationTokenSource]::new([TimeSpan]::FromSeconds($TimeoutSeconds))
try {
    $socket.ConnectAsync([Uri]("ws://127.0.0.1:$Port"),$cancel.Token).GetAwaiter().GetResult()
    $requestId=[Guid]::NewGuid().ToString()
    $code=Get-Content -LiteralPath $CodeFile -Raw -Encoding UTF8
    $payload=@{type='execute_python';request_id=$requestId;code=$code;timeout=10000;capture_output=$true}|ConvertTo-Json -Compress
    $bytes=[Text.Encoding]::UTF8.GetBytes($payload)
    $socket.SendAsync([ArraySegment[byte]]::new($bytes),[Net.WebSockets.WebSocketMessageType]::Text,$true,$cancel.Token).GetAwaiter().GetResult()
    while($socket.State -eq [Net.WebSockets.WebSocketState]::Open){
        $stream=[IO.MemoryStream]::new()
        try {
            do {
                $buffer=[byte[]]::new(65536)
                $received=$socket.ReceiveAsync([ArraySegment[byte]]::new($buffer),$cancel.Token).GetAwaiter().GetResult()
                if($received.MessageType -eq [Net.WebSockets.WebSocketMessageType]::Close){throw 'Narsha closed the connection'}
                $stream.Write($buffer,0,$received.Count)
            } while(-not $received.EndOfMessage)
            $message=[Text.Encoding]::UTF8.GetString($stream.ToArray())
        } finally {$stream.Dispose()}
        $response=$message|ConvertFrom-Json
        if($response.request_id -eq $requestId -and $response.type -eq 'python_result'){
            Write-Output $message
            if(-not $response.success){exit 1}
            break
        }
    }
} finally {$socket.Dispose();$cancel.Dispose()}
