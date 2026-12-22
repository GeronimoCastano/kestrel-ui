# Crash reports

When your app stops on an error, its next launch can offer to send you a report.
You choose where reports go. Nothing leaves the computer until the person who
uses the app agrees.

## Turn it on

Pass one of these to `run`:

```kestrel
run("Counter", 320, 180, Counter(), view,
    crashes = toGitHub("me/counter"))?
```

| From `kui.crashes` | What **Send Report** does |
|---|---|
| `toGitHub("me/counter")` | opens a new issue in the browser with the report filled in |
| `toEmail("help@example.com")` | opens an email to you with the report filled in |
| `toUrl("https://example.com/crash")` | sends the report to your server |

A public GitHub issue is as public as its repository, and people need an account
to post it. Prefer an email address or a server for people who are not
developers.

After a crash, the next launch asks once. People can read the report first with
**Show Report**, send it, or choose **Don't Send**, which deletes it.

## What a report holds

```text
App: Counter 1.2.0
System: macOS 27.0, arm64
Started: 2026-12-22 07:15 UTC

main.kes:17:32: runtime error: List index out of bounds
  items[process.args.length() + 5]

Stack:
…
```

A report holds the app's name and version, the system, the start time, what the
app wrote to standard error, and the stack. The app replaces the home folder with
`~` before it sends anything. Anything that you print to standard error ends up
in the report, so keep passwords and messages out of it.

The report covers runtime errors, an `Error` that `run` returns, calls nested too
deep, and memory faults. An app that the system or a person ends by force leaves
no report.

## Receive reports on your server

`toUrl` sends a `POST` request with this JSON:

```json
{"app": "com.example.counter", "version": "1.2.0", "report": "App: Counter 1.2.0\n…"}
```

Answer with a status from 200 to 299. For any other answer the app keeps the
report and asks again at the next launch. Anyone can send to that address, so
limit the size and the rate of what you accept.

## Where it works

Reports work in packaged apps on macOS, Windows and Linux. A development build
shows its errors in the terminal and saves nothing. On iPhone and Android, App
Store Connect and the Play Console collect crashes, so the argument does nothing.

`make test.crashes` crashes a packaged app in each of these ways on macOS and
Linux and checks the reports.
