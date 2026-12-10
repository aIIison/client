# Submitting runs to the boards

Issue #937. The client can submit a finished challenge mode run, with its demo, to the Portal 2
boards under the player's account, the way SourceAutoRecord's auto-submit does. It is **off by
default** and doesn't ship until verifiers approve the client for submissions (decisions log,
2026-12-09).

## What the boards offer (checked 2026-12-09)

Public pages and the boards' public source only; nothing was signed in to and no key was made.

**Keys.** A player signs in through Steam and opens Settings, Account
(`https://preview.portal2.sr/more/settings?tab=account`). The "SAR auto-submit" section makes a
key (`POST /api/v1/user/submit-key`, signed in by the session cookie), shows it **once** with a
Copy button and a Download button, and can remove it (`DELETE`) or make a new one, which stops the
old one working. The download is SAR's key file: `autosubmit_beta.key` on preview.portal2.sr,
`autosubmit.key` on board.portal2.sr, holding a host line and a key line per board
(`preview.portal2.sr\n<key>\n`). The old boards (board.portal2.sr, `p2sr/Portal2Boards`) show the
key ("auth hash", 32 letters and digits) on the profile editor, with Copy and Regenerate.

**No hand-back.** Neither site can give a key to an app by itself: the settings page takes no
redirect or callback parameter (its only search parameter is `tab`), there is no device-code
endpoint, no URL scheme, and the key only ever reaches the page that made it. One-click linking
needs a change on the boards (the proposal below).

**The SAR API** (`/api-v2`, form posts, `multipart/form-data`, every call with the key as
`auth_hash`):

| Endpoint | Takes | Answers |
|---|---|---|
| `validate-user` | `auth_hash` | 200 `{"userId": "<steam id>"}`; 400 "User validation failed" for a bad key |
| `current-pb` | `auth_hash`, `mapId` | 200 the player's current PB row (`score` in centiseconds) or `{}` |
| `auto-submit` | `auth_hash`, `mapId` (the Steam map id), `score` (centiseconds), `demoFile` (the `.dem`), optional `comment` | 200 the new changelog row; 400 for a missing field |
| `top-scores` | `auth_hash`, `mapId`, `before`, `after` | the board around the player (not used) |

## What the client does

**Linking.** Settings, Demos & boards, "Submitting runs": the section's heading button reads
**Link account**. It opens the boards' key page in the browser and turns into **Paste key**. The
player makes the key there and presses Copy (or keeps the downloaded key file open and copies its
text); one press of Paste key reads the clipboard once, takes the key out of it (a bare key, or
the key file's text, from which the line for this board is used), checks its form (16 to 128
letters and digits) and asks the boards' `validate-user` whether it works. The clipboard is read
only on that press, never in the background. Linked, the button reads **Unlink**, and the toggle
row's note says which key it is by its last four characters. Unlink forgets the key at once.

**The key** is kept in `<user data>/board_account.json` with the board's host it was made for,
and is only ever sent to that host. It is never logged, never written into `config.ini` and never
shown whole. A key for preview.portal2.sr doesn't go to board.portal2.sr after the boards move:
the player links again.

**Which runs.** Only a run that counts, all of these, with any doubt a refusal:
- the "Submit runs to the boards" setting is on and an account is linked;
- Run mode, the timer's attempt is legal (no practice tools, cheats or reason bits) and saved, and
  every active feature is `allowed` (the Run-mode badge shows no "pending approval");
- a finished single player challenge mode attempt on a chamber the boards know, with its demo
  recorded (coop runs aren't submitted yet: the boards pair the two runners' submissions, which
  needs the partner and is left to a follow-up);
- faster than the player's time on the boards when the client knows it, and the boards' own
  `current-pb` says it is faster than the PB there, just before the post;
- never from a scripted test (`-p2sr_test`), unless that test pointed the client at its own fake
  server on 127.0.0.1 (`board_submit.test_url` in `config.ini`, honoured only with `-p2sr_test`).

**Sending.** Each run goes into a queue in `<user data>/board_submit.json`, which survives a
restart. The leaderboard's network worker sends it, never the game thread: `current-pb`, then
`auto-submit` with the demo. The first try waits two seconds, while the finished demo moves into
the demos folder on the demos' own worker; a demo that still can't be read is tried twice more as
soon, then given up. A network failure, a timeout or a 5xx tries again after 30 s, 1, 2,
4 ... minutes, at most an hour apart, eight times in all; a 4xx is the boards' answer and isn't
tried again. The last finished entries stay in the file for the history.

**What the player sees.** A quiet toast when a run was submitted, isn't a PB on the boards or
couldn't be sent; a line in the run-finished panel ("Sending to the boards", then the answer);
and, in the chamber's PB history, "submitted", "sending" or "not sent" beside a PB set with the
client. `p2sr_status` prints whether it is on, the account's state by the key's last four
characters, and how many runs wait.

## Tests

- `tests/test_board_submit.cpp`: the key, the form, the rules, the files and the answers, then
  linking, submitting, retries with backoff, the queue across a restart, giving up and unlinking,
  all against an in-memory fake of `/api-v2` and a fake clock. Every key is made up.
- `tests/game/board_submit.ps1`: one hidden game run (`scripts/game_test.ps1`) that finishes
  Portal Gun in challenge mode with the client pointed at a fake board this script serves on
  127.0.0.1, and checks that the fake board got `current-pb` and then `auto-submit` with the key,
  the chamber's id, the time in centiseconds and the demo, and that the key shows in no log.

## Proposal for the boards: a key for an app in one click

For the one-click linking the maintainer asked for, the boards would need one of these. The first
is the one we'd ask for; both are standard and small.

### A. A loopback redirect with a one-time code (RFC 8252, with PKCE)

1. The client starts a listener on `127.0.0.1` on a free port, makes a random `state` and a PKCE
   verifier, and opens
   `https://preview.portal2.sr/link-app?client=P2SR%20Client&redirect_uri=http://127.0.0.1:<port>/board-link&state=<state>&code_challenge=<S256 of the verifier>`.
2. The site signs the player in through Steam if needed and asks: "P2SR Client wants to submit
   runs for you. Allow?" It accepts only `http://127.0.0.1:<port>/…` or `http://[::1]:<port>/…` as
   `redirect_uri`.
3. On Allow it redirects to `redirect_uri?code=<one-time code>&state=<state>`. The code is short
   lived (a minute) and works once. The key itself never appears in a URL or the browser's history.
4. The client checks `state`, closes the listener and posts `code` and the verifier to a new
   `POST /api-v2/link-app`, which answers with a key.

### B. A device code (RFC 8628)

`POST /api-v2/device-code` answers `{device_code, user_code, verification_uri, interval}`; the
client opens `verification_uri?user_code=…`, the player approves, and the client polls
`POST /api-v2/device-token` every `interval` seconds until it gets the key. No listener is
needed, at the cost of polling for a minute or two.

### Either way: a key per app

Today an account has one key and making a new one stops the old one. A key made for the client
would then break the player's SAR auto-submit file. Keys per app (named, listed on the Account tab,
each removable on its own) avoid that. The `/api-v2` endpoints wouldn't change.

Once the boards have either, the client's Link account starts it instead of opening the key page,
and Paste key stays as the fallback.
