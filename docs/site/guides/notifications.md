# Notifications

`notify(app, title, body)` queues a local notification. `nativeAvailable(app,
"notification")` reports whether the platform bridge is present. iOS and macOS
require the user's permission; `requestNotificationPermission` shows the system
prompt. Android requires the notification channel and the POST_NOTIFICATIONS
permission on API 33 and above. A denied or unavailable state returns an error,
not a silent success.

For a scheduled reminder, schedule it from app state and handle the response
event. Do not add a background daemon on iOS; the OS owns wakeups. For badges,
local notification categories belong in the app manifest. The docs examples use
offline fixture notifications so CI never asks for a real permission.
