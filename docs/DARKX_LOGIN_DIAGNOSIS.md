# DARK X — Login Mismatch Diagnosis & Fix

Date: 2026-12-04
Components checked:
- App: `System Update 1` (package `com.openai.gptchat`)
- Engine: `DARKxKERNAL-Fixed` (built binary `com.openai.gptchat`)
- Server: `connect.php` (`https://kebluuu.vipsite.in/darkx/connect.php`)

---

## TL;DR — 2 real blockers

| # | Blocker | Where | Status |
|---|---------|-------|--------|
| 1 | Handshake salt mismatch | App `LoginActivity` + `MainActivity` | **FIXED in app** |
| 2 | Server maintenance flag is ON | DB table `onoff`, row `id=11` | **RESOLVED — flag is now on; login returns key-level errors instead of `SERVER UNDER MAINTENANCE`** |

Everything else (secret key, game tag, URL, offsets key, offsets decrypt) matches.

> Update (2026-12-04, later): re-tested on device — the panel now answers past the
> maintenance check. With an unregistered test key it returns
> `USER OR GAME NOT REGISTERED`, which is the expected key-level response.
> A real Dark X license key should now log in.

---

## Blocker 1 — Handshake salt mismatch (root cause)

The app and the engine compute the session hash with **different salts**, so the engine's
`SESSION_VERIFIED` hash never matches what the app expects.

| Side | Salt used |
|------|-----------|
| App (before fix) | `OG_PROJECT_SECRET_SALT_777` |
| Engine salt1 | `KEBLU_VIP_ULTRA_STEALTH_SALT_999` |
| Engine salt2 (returned) | `f1c7d0c2e5849336c2e8a467dfh9d553` |
| Engine salt3 | `f1c7d0a2e5849b36c2e8a1074bf9d5e3` |

Proof (nonce `test1234`):

```
app   md5(test1234 + OG_PROJECT_SECRET_SALT_777)          = 712341fbada6424626752e38c3a21f73
salt2 md5(test1234 + f1c7d0c2e5849336c2e8a467dfh9d553)    = 9263eaf93dec051d2a3965ef49998d66
engine SESSION_VERIFIED (real device run)                 = 9263eaf93dec051d2a3965ef49998d66
```

The engine always returns `md5(nonce + salt2)`. The app expected the `OG_PROJECT...` hash,
so `handshakeVerified` stayed `false` and login always fell back to the login screen.
The same mismatch also made `--auth-only` (ghost auth) return `-1`.

### PROVEN on the installed APK (post-fix verification)

The engine was extracted **from the installed APK itself** and run with the same salt the
app decodes from its own dex:

```
engine size: 5796496
nonce: abc12345
engine SESSION_VERIFIED : 39ac0affb5d1ece2413a35dcb8db243f
app decoded salt        : f1c7d0c2e5849336c2e8a467dfh9d553
app expected hash       : 39ac0affb5d1ece2413a35dcb8db243f
RESULT: HANDSHAKE MATCH ✅
```

The built `classes.dex` contains the new Base64 `ZjFjN2QwYzJlNTg0OTMzNmMyZThhNDY3ZGZoOWQ1NTM=`
and the plain `f1c7d0c2e5849336c2e8a467dfh9d553`; the old `T0dfUFJPSkVDVF9TRUNSRVRfU0FMVF83Nzc=`
/ `OG_PROJECT_SECRET` strings are gone. So the fix is live in the installed APK.

### Fix applied (app side, no binary rebuild needed)

- `LoginActivity.calculateHandshake()` salt Base64:
  - old: `T0dfUFJPSkVDVF9TRUNSRVRfU0FMVF83Nzc=`  (`OG_PROJECT_SECRET_SALT_777`)
  - new: `ZjFjN2QwYzJlNTg0OTMzNmMyZThhNDY3ZGZoOWQ1NTM=`  (`f1c7d0c2e5849336c2e8a467dfh9d553`)
- `MainActivity` service-mode handshake (2 places): salt changed to
  `f1c7d0c2e5849336c2e8a467dfh9d553`.

### Salt contract (important for future binary builds)

If you rebuild the engine from `DARKxKERNAL-Fixed`, the app salt **must** equal the engine's
`salt2` in `jni/src/main.cpp`:

```cpp
std::string salt2 = oxorany("f1c7d0c2e5849336c2e8a467dfh9d553");
```

If you change `salt2`, update the app Base64 too:

```bash
echo -n 'NEW_SALT' | base64
```

---

## Blocker 2 — Server maintenance is ON

`connect.php` returns `SERVER UNDER MAINTENANCE` **before** signature/key validation:

```php
$maintQ = mysqli_query($conn, "SELECT status, myinput FROM onoff WHERE id=11 LIMIT 1");
if ($maintRow['status'] === 'off') {
    echo json_encode(["status" => false,
        "reason" => $maintRow['myinput'] ?: 'SERVER UNDER MAINTENANCE']);
    exit;
}
```

This is exactly the message the engine printed. So even a valid key fails while the flag is off.

### Fix (run on server DB or toggle in admin panel)

```sql
UPDATE onoff SET status = 'on' WHERE id = 11;
-- optional: clear custom maintenance text
UPDATE onoff SET myinput = '' WHERE id = 11;
```

If the panel stores `1/0` instead of `on/off`, set the "online" value the panel expects.

---

## Blocker 3 — Key must belong to Dark X, not Dragon Loader

`connect.php` rejects keys whose `keys_code.game = 'KEBLU-ON-FIRE'`:

```php
if ($keyRow['game'] === 'KEBLU-ON-FIRE') {
    echo json_encode(["status" => false,
        "reason" => "THIS KEY IS FOR DRAGON LOADER, NOT DARK X"]);
    exit;
}
```

When generating a key, make sure the game is the Dark X game (e.g. `DARK-KEBLU`), not the
Dragon Loader one. Also ensure `status = 1` and a valid `expired_date`/`duration`.

---

## Verified matches (no change needed)

| Item | Server | Engine | Status |
|------|--------|--------|--------|
| Secret key | `d4a8f9c1e7025b3e6a91c84f2b0d7e5a19c63b8e4f702a5d9e18b4c7a3f0e2d6` | same | ✅ |
| Game tag | `DARK-KEBLU` (default) | `DARK-KEBLU` | ✅ |
| Login URL | `https://kebluuu.vipsite.in/darkx/connect.php` | XOR-decoded same | ✅ |
| Offsets static words | `8e9b1c4f...e1f3a5b` | same | ✅ |
| Offsets decrypt | `sha256(user_key + static_words)` then XOR bytes 0..7 | same | ✅ |
| Sign algorithm | `sha256(user_key + serial + game + secret)` (legacy) | same | ✅ |
| Heartbeat | `sha256(user_key + serial + game + secret)` | same | ✅ |

### Signature — exact match confirmed

Engine `Login()` (`jni/src/Login/Jni_Stuff.h:249`):

```cpp
signRaw = user_key + UUID + getGameName() + "d4a8f9c1...a3f0e2d6";
sign    = sha256(signRaw);
form    = game=DARK-KEBLU&user_key=<key>&serial=<UUID>&sign=<sign>&version=2.0
```

Server default branch (`connect.php:519`):

```php
$expectedLegacy = hash('sha256', $uKey . $sDev . $game . $secretKey);
```

`serial` = `UUID` = cleaned `ro.build.display.id + ro.hardware + ro.serialno`.
So server `expectedLegacy` == engine `sign` byte-for-byte. ✅

### `KEBLU_SRV_SECRET_999_OP` / `KEBLU_CLNT_SECRET_999_OP` are DEAD CODE

`generateServerSign()` / `generateClientSign()` in `Jni_Stuff.h` are **never called**
anywhere in the source (grep shows only their own definitions). The real login uses the
plain `DARKX_SECRET_KEY` SHA-256 above. So those two constants do **not** need to match
the server and cannot cause a login failure.

### Response `token` is not verified by the engine

The engine reads only `data.offsets`, `data.expiry`/`expiry_date`/`expired_date`,
`data.seller`/`reseller`. It does **not** recompute or check `data.token`, so the
`md5("$game-$uKey-$cleanDev-" . DARKX_STATIC_WORDS)` token formula is irrelevant to login.


---

## Notes / gotchas

1. **APK signature check is unused by this flow.** `connect.php` has an `app_cert` check for
   `action=verify_key` against cert `5c77ada8...`, but the engine never calls `verify_key`
   (only default login + heartbeat). Debug APK works. If you later enable `verify_key` or the
   `payload`/download-token flow, the debug certificate will be rejected — you must sign with
   the official release key (or update the fingerprint in `connect.php`).

2. **Package name is not embedded in the binary.** Verified: no `android.system.svc`,
   `com.openai.gptchat`, or `com.sys.log.service` strings in the ELF. The engine works from
   any path/name. Only the asset **filename** matters to the app.

3. **Binary name is already correct.** `jni/Android.mk` has
   `LOCAL_MODULE := com.openai.gptchat`, and `libs/arm64-v8a/com.openai.gptchat` is
   byte-identical to the APK asset (md5 `65d1d6c888c1f2b32701f43baec60e14`).

4. **Dead code:** `verify_loader_process()` / `check_ancestor_loader()` in `jni/src/main.cpp`
   check for `com.sys.log.service`, but neither function is called. If you ever enable them,
   change the string to `com.openai.gptchat`.

5. **Two different HWIDs exist:**
   - Displayed "Hardware ID" = DJB2 hash of serial (`get_hwid()` in `main.cpp`)
   - Sent to server = `settings get secure android_id` (`get_device_hwid()` in `Jni_Stuff.h`)

   Auto-registration works, but if you manually bind a device in the panel using the displayed
   ID, it will not match. Bind using the Android ID (or fix the display to show the same value).

6. **App key storage is correct:** `LoginActivity` saves `license_key` to `RecorderPrefs`,
   and `MainActivity` reads the same store. No change needed.

---

## Live engine run (end-to-end proof)

Running the engine (extracted from the installed APK) with a challenge + dummy key:

```
ENGINE_READY
SESSION_VERIFIED:9263eaf93dec051d2a3965ef49998d66      ← handshake OK
[●] Authenticating session with server...
✗ Authentication Failed: SERVER UNDER MAINTENANCE      ← reached server, only blocker
... [>] Enter License Key:                              ← back to prompt
=== EXIT: 0 ===
```

This proves: engine starts → handshake verifies → signed request goes to the server →
server responds. The only reason login stops is the maintenance flag. Nothing in the
app↔engine↔server chain is broken.

> Note: the maintenance check in `connect.php` runs **before** the signature check, so this
> run does not exercise the signature. The signature is guaranteed by construction:
> engine `signRaw = user_key + UUID + game + secretKey` is byte-identical to the server's
> `expectedLegacy = sha256($uKey . $sDev . $game . $secretKey)`. Once maintenance is off,
> a valid key will pass the signature gate.

## App now shows the real failure reason

Previously every failure showed a generic `Security or Key Error.` which made debugging
impossible. The app now strips the engine's ANSI colour codes and surfaces the exact
server/engine message on the login screen (red text under the button).

Implemented in `LoginActivity.startEngineAndAuth()`:

- `stripAnsi(line)` removes `ESC[...m` sequences (and orphaned `[0m` remnants).
- Captures `Authentication Failed: <reason>` → e.g. `SERVER UNDER MAINTENANCE`.
- Captures `Please turn off active VPN`, `Network or internal error`, `Stored key is
  invalid or expired`.
- Breaks the 15s wait as soon as a failure is seen, so the user gets feedback fast.

Verified on the device with key `TEST4`:

```
text="CYBER X LOADER"
text="Verify your license to continue"
text="VERIFY LICENSE"
text="SERVER UNDER MAINTENANCE"
```

Screenshot: `/home/ubuntu/test4_result.png`.

Common reasons you may now see:

| Displayed text | Meaning |
|----------------|---------|
| `SERVER UNDER MAINTENANCE` | `onoff.id=11` is off — fix the server flag |
| `KEY EXPIRED` / `Expired` | key past `expired_date` |
| `INVALID KEY` / `Invalid` | key not found or `status!=1` |
| `MAX DEVICE` / `DEVICE` | device slot already used |
| `Please turn off active VPN` | VPN detected by the engine |
| `Key rejected by server.` | failure with no parseable reason |

## How to test after fixes

1. Server: set `onoff.id=11` to the online value.
2. Install the rebuilt APK (`ChatGptPro-debug.apk`).
3. Enter a valid Dark X key (not Dragon Loader, `status=1`, not expired).
4. Expected engine output:
   ```
   ENGINE_READY
   SESSION_VERIFIED:<md5(nonce+salt2)>
   ... Status : ACTIVE
   LOADER_DATA_EXP:<date>
   ACTIVE
   ```
5. App should move to the main screen, and the engine should open the overlay.

If it still fails, capture:
```bash
adb logcat -b crash -d
```
and the exact engine stdout/status text.
