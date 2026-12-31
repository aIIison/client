# Submitting runs to the boards

The client can link the player's account on the Portal 2 boards, and submit a finished challenge mode run with its demo
under it, the way SourceAutoRecord's auto-submit does. **Linking works. Submitting is held back** until the boards'
verifiers approve the client: `submitting_approved` in `src/features/board_submit/submit_rules.h` is `false`, and while
it is, nothing goes to `auto-submit`, no run is put into the queue and the queue's file isn't even read, whatever a
settings file says. Only a scripted test with a fake board on this computer gets past it. The hold is in two places that
don't depend on each other: the queue never opens, and `BoardSubmit::post` lets nothing about a run out to a real board,
whoever asks for it. There is no setting, command or start option for it: only a new build can change it.

## Switching it on

1. Set `submitting_approved` to `true`. The row in Settings then works for every linked account; it starts off.
2. Take the sentences about the hold out of this page and `docs/plan.md`.

`test_hold` in `tests/test_board_submit.cpp` proves the hold and has nothing left to prove then: delete it, with
`approval_note` and its use in `BoardSubmit`.

## What the boards offer (checked 2026-12-29)

Public pages, their public scripts and public source only; nothing was signed in to and no key was made.

**Keys.** A player signs in through Steam and opens Settings, Account
(`https://preview.portal2.sr/more/settings?tab=account`). The page makes a key, shows it **once** with a Copy and a
Download button, and can remove it or make a new one. **A new key stops the old one**, and the page asks before it does.
Copy and Download give the same text, SourceAutoRecord's key file: a host line and a key line per board. The file is
`autosubmit_beta.key` on preview.portal2.sr and `autosubmit.key` on board.portal2.sr; those are two keys, for two boards.

**The client's is board.portal2.sr's** (#2338), though it reads the times from preview.portal2.sr: that site is read-only for
now. board.portal2.sr shows the key under Edit profile (`https://board.portal2.sr/editprofile`), to copy, with no Download
button.

**No hand-back.** Neither site can give a key to an app by itself (preview.portal2.sr's build of 2026-12-13): the
settings page takes no parameter but `tab`, and there is no redirect or callback, no device code and no URL scheme. The
key only ever reaches the page that made it. The proposal below is what we'd ask for.

**SourceAutoRecord's file.** The boards' page tells players to save it in `Portal 2/portal2`. SAR's public source reads
`autosubmit.key` through the game's search paths and then from the game's folder; only the boards' page names
`autosubmit_beta.key`, which SAR's beta build reads. The file can also hold a token for lp.portal2.sr, which is no key of
the boards' and is never taken.

**The SAR API** (`/api-v2`, form posts, `multipart/form-data`, every call with the key as `auth_hash`):

| Endpoint | Takes | Answers |
|---|---|---|
| `validate-user` | `auth_hash` | 200 `{"userId": "<steam id>"}`; 400 "User validation failed" for a bad key |
| `current-pb` | `auth_hash`, `mapId` | 200 the player's current PB row (`score` in centiseconds) or `{}` |
| `auto-submit` | `auth_hash`, `mapId` (the Steam map id), `score` (centiseconds), `demoFile` (the `.dem`), optional `comment` | 200 the new changelog row; 400 for a missing field |
| `top-scores` | `auth_hash`, `mapId`, `before`, `after` | the board around the player (not used) |

**Coop.** The client refuses coop runs. On the old boards each player's auto-submit files a run of their own, with the
partner's name as its comment. On the new ones a coop run is one run of both players: the partner is read from the demo,
and the run is pending until the partner adds theirs. How `auto-submit` pairs the two halves there isn't in any public
source, and a wrong guess would file wrong runs under two names. Ask the boards before changing it.

## Linking

The row "Boards account" in Settings, Demos & boards (`submit_rows.cpp` has its texts for every state). A key comes from:

- **SAR's file.** With one in the game's folder (`portal2/` first, then the folder itself) the row offers
  **Use SAR's key**. The file is only ever read, and only its line for this board is used. Nothing is made anew, so SAR
  keeps working.
- **The Download button.** **Link account** opens the boards' key page. For five minutes the client looks every two
  seconds in the player's Downloads folder for a key file newer than the press, also as `autosubmit_beta (1).key`. It
  reads files of that name only and deletes none. It stops with the key, with Cancel or when the time is over.
- **The clipboard.** **Paste key** takes a copied key, or the whole text the Copy button gives. The clipboard is read at
  that press only.

A key is 16 to 128 letters and digits. `validate-user` says whose it is: linked, the row shows the player's name when it
is the account the client knows, else the key's last four characters. A key the boards refuse (400 or 401) is forgotten.
When they don't answer, or something in front of them does, the key is kept and checked at the next start or with
**Check again**. **Unlink** forgets it at once.

**The key stays secret.** It is in `<user data>/board_account.json` and in no other file of ours, owner-only on Linux. It
goes only to the board it was made for, over https, and only to portal2.sr. It is in no log, status, toast or settings
file, so neither in an export nor in a demo; mods can't ask for it. `p2sr_status` says only how the account stands.

## Submitting, once it is approved

**Which runs.** Only a run that counts (`submit_rules.cpp`, and any doubt is a refusal): the row is on and the account
linked; the player's own finished single player attempt, in Run mode, legal and saved, with nothing on that isn't
verified; on a chamber the boards know, with its demo; and faster than the player's time there, as far as the client
knows it.

**Its demo.** A finished run waits until its own demo is in the demos folder, and takes the name it got there: the one it
was meant to get may be another demo's. One whose demo couldn't be saved isn't sent. `Demos` numbers the attempts for this
(`finished_attempt`, `m_attempt_filed`).

**Sending.** Then the run goes into `<user data>/board_submit.json`, which survives a restart. The leaderboard's network
worker sends it, never the game thread: `current-pb` once more, then `auto-submit` with the demo when the run is faster.
With no answer it tries again after 30 s, 1, 2, 4 ... minutes, at most an hour apart and eight times in all. A 4xx is the
boards' answer and isn't tried again. A key that stopped working makes the run wait for the same player's next one; it
never goes under another account.

**What the player sees.** A line on the run-finished panel and, in the chamber's history, "submitted", "sending" or
"not sent" beside a PB set with the client. A toast says when a run was submitted or couldn't be.

## Tests

- `tests/test_board_submit.cpp`: the parts, every way to link, the hold, sending, retries, the queue across a restart,
  refusals and that no key leaks, against a fake `/api-v2` in memory and a fake clock. Every key is made up.
- `tests/game/board_submit.ps1`: one hidden game run against a fake board on 127.0.0.1. It links with SAR's key, unlinks,
  links with a downloaded one, and submits a finished Portal Gun attempt with its demo.

A scripted test has folders of its own for the game's and for Downloads (`game/` and `downloads/` in its user data), opens
no browser, reads no clipboard and can't reach the real boards: without `board_submit.test_url` it has no board at all.

## Proposal for the boards: a key for an app in one click

With one of these the client would get its key without a file or the clipboard. The first is the one we'd ask for; both
are standard and small.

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

Once the boards have either, Link account starts it instead of opening the key page, and Paste key stays beside it.
