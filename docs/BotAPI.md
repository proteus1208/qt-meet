# QtMeet Bot API v1

Bots are service accounts for posting and reading group and channel messages. Each bot needs its own key. It cannot log in to the desktop app, send direct messages, become an owner, or access Admin news.

## Create and connect

1. Start the server and open **Automations → Create bot**. Give it a descriptive name. Copy the key before closing the dialog. Only a hash is stored on the server.
2. Run the integration on the server machine. The base URL is `http://127.0.0.1:7401/api/v1` with the default listen settings. Use the actual HTTP media port. The listener must accept loopback connections. A listener bound only to a LAN interface cannot serve the local API.
3. Set the integration process environment variable `QTMEET_BOT_KEY` from your secret store. Send `Authorization: Bearer <key>` on every request. Never include the key in URLs, source control, client-side code or logs.
4. Use `getChats` to find a group or channel. Send `requestJoin` once. The owner approves it in **Groups & channels → Requests**. The owner can enable channel posting under **Members → Make writer**.

Only loopback connections are accepted. For a remote integration, terminate HTTPS on a reverse proxy on the same host. Forward only `/api/v1/` to the loopback listener. Require access controls at the proxy, preserve the authorization header, disable request logging of secrets, buffer request bodies and forward a Content-Length. Keep the media and hosted-file paths outside the proxy route. Direct HTTP over the LAN is unsupported.

## First message with PowerShell

These examples use PowerShell 7. Replace the example chat ID with a value from `getChats`. IDs are decimal strings to avoid precision loss.

```powershell
$base = 'http://127.0.0.1:7401/api/v1'
$headers = @{ Authorization = "Bearer $env:QTMEET_BOT_KEY" }
Invoke-RestMethod "$base/getMe" -Headers $headers
(Invoke-RestMethod "$base/getChats" -Headers $headers).result
$chat = '12'
$body = @{ chat_id = $chat } | ConvertTo-Json
Invoke-RestMethod "$base/requestJoin" -Headers $headers -Method Post -ContentType application/json -Body $body
```

After approval, check that the chat has `writable: true` before posting.

```powershell
$body = @{ chat_id = $chat; text = 'The nightly build passed.' } | ConvertTo-Json
Invoke-RestMethod "$base/sendMessage" -Headers $headers -Method Post -ContentType application/json -Body $body
$messages = (Invoke-RestMethod "$base/getHistory?chat_id=$chat&limit=25" -Headers $headers).result
$messages | Select-Object id, name, text, file_id
```

## Upload and download

`sendFile` sends the binary body directly as one attachment message. Do not wrap the file in form data or Base64. Choose the destination path yourself when downloading.

```powershell
$file = Get-Item -LiteralPath './report.pdf'
$name = [Uri]::EscapeDataString($file.Name)
$response = Invoke-RestMethod "$base/sendFile?chat_id=$chat&name=$name" -Method Post -Headers $headers -ContentType application/octet-stream -InFile $file.FullName
$id = $response.result.file_id
Invoke-WebRequest "$base/getFile?file_id=$id" -Headers $headers -OutFile './received-report.pdf'
```

## Methods

| Method | Input | Successful result |
| --- | --- | --- |
| GET /getMe | None | Bot ID and name |
| GET /getChats | None | Discoverable groups and channels with id, name, channel, pending, member and writable flags |
| POST /requestJoin | JSON with chat_id | "pending" until the owner decides |
| GET /getHistory | chat_id, optional before and limit | Up to 100 messages, oldest first within the newest page. The default limit is 50. Use the first ID as the exclusive before cursor for an older page. |
| POST /sendMessage | JSON with chat_id and text | message_id and an empty file_id. Text must contain 1–8192 characters after trimming. |
| POST /sendFile | Query parameters chat_id and URL-encoded name, binary body | message_id and file_id. The file must contain 1 byte to 8 MiB. |
| GET /getFile | file_id, optional Range header | Raw bytes for an attachment in an accessible conversation |

History rows contain id, sender_id, name, timestamp_ms (UTC milliseconds since the Unix epoch), deleted, text and an optional file_id. Deleted rows omit text and file_id. For polling, save the latest processed ID and deduplicate by message ID. If more than one page arrived, walk backwards until reaching that ID. Posting twice creates two messages. Check history before retrying a send that timed out.

## Responses, limits and moderation

JSON responses have the form `{"ok":true,"result":{"message_id":"817","file_id":""}}` or `{"ok":false,"error":"writer_required"}`. File downloads use HTTP range responses, including 206 and 416. Check the HTTP status before handling a downloaded body.

| HTTP status | Meaning |
| --- | --- |
| 400 | Invalid input, missing Content-Length or a duplicate application from a member |
| 401 | Invalid, rotated, blocked or temporarily restricted key |
| 403 | Local access, membership or writer permission required |
| 404 | File unavailable or unknown operation |
| 413 | JSON exceeds 64 KiB or file exceeds 8 MiB |
| 429 | More than 120 authenticated requests per bot in 60 seconds, or four request bodies already in progress. Pause and retry with backoff. |
| 500 | Server storage error |

POST requires Content-Length and a complete body within 30 seconds. Chunked uploads are unsupported. Opening **Automations → Rotate key** immediately invalidates the previous key. **Access** can block a bot indefinitely, restrict it for six hours or restore it early. Account restrictions survive server restarts. Rate counters cover the most recent 60 seconds in the current server process.
