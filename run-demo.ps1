# 一键演示：启动 1 个服务器 + 3 个客户端（Alice / Bob / Carol），自动登录并保持在线
# 用法：在 PowerShell 中执行   .\run-demo.ps1          （默认端口 8888）
#                             .\run-demo.ps1 -Port 8899
param([int]$Port = 8888)

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$server = Join-Path $root "build\chatserver\release\chatserver.exe"
$client = Join-Path $root "build\chatclient\release\chatclient.exe"

if (-not (Test-Path $server)) { throw "找不到 $server，请先在 Qt Creator 或命令行编译一次" }
if (-not (Test-Path $client)) { throw "找不到 $client，请先在 Qt Creator 或命令行编译一次" }

Start-Process -FilePath $server -ArgumentList "--port", $Port, "--autostart" -WorkingDirectory (Split-Path $server)
Start-Sleep -Seconds 2

$names = @("Alice", "Bob", "Carol")
$greetings = @("大家好，我是Alice", "我是Bob，广播收到了", "我是Carol，我也在线")

for ($i = 0; $i -lt $names.Count; $i++) {
    Start-Process -FilePath $client `
        -ArgumentList "-n", $names[$i], "-c", "--auto-reconnect", "--send", $greetings[$i] `
        -WorkingDirectory (Split-Path $client)
    Start-Sleep -Milliseconds 600
}

Write-Host "已启动服务器（端口 $Port）和 3 个客户端，可以开始演示广播 / 私聊 / 断开重连。" -ForegroundColor Green
