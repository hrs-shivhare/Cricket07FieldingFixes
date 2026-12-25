# Cricket 07 Fielding Fixes v1.24

Fielding Fixes is a Windows x86 ASI plugin for EA SPORTS Cricket 07. It changes fielding, catching, throwing, running between wickets and LBW decisions. It also provides independent wicketkeeper placement and camera visibility controls.

## What changes in a match

### Fielding and throwing

- **Fielders react after contact.** The release adds a 200 ms delay after the ball hits the bat before ordinary fielders react and the game chooses an outfielder. The wicketkeeper and fielders using the slip animation can react during that delay. Ball physics continue throughout.
- **Agility counts on exceptional efforts.** Higher Agility now gives a higher chance to pass the exceptional-effort check. Five other checks compared the game's encoded Agility with thresholds it could never reach. The plugin makes those checks use the intended decoded rating thresholds.
- **Automatic ground dives return.** Four previously blocked dive actions can now be considered when the fielding scan finds no clean pickup. The release requires at least 80 Agility and gives an eligible scan a 20% chance to consider a dive. Reach, geometry and the exceptional-effort check still determine eligibility.
- **More variety in spectacular catches.** Eligible forward diving catches, jump catches, running-back catches and skiers receive extra weight when the game chooses a catch animation. A separate catch roll determines whether the fielder holds on.
- **Dives and slides after a miss have separate Agility thresholds.** The release sets both to 80. These thresholds govern reactions after a failed fielding effort.
- **Better Accuracy gives a tighter throw.** The corrected relationship applies to normal throws and throws after collision recovery. The release also increases the contribution of Arm Strength to throws.

### Catches and bounce

- **Outfield catches can be dropped beyond 40 m.** The random catch roll still applies more than 40 m from the centre of the pitch. The release adjusts ordinary and exceptional catches separately, giving ordinary outfield catches a more generous roll and exceptional catches a tougher one.
- **High skiers get harder to hold.** Above 4 m, each full 4 m of predicted peak height takes five points off the catch threshold. The stock height bonus works in the opposite direction.
- **Close catches and diving catches have separate rolls.** The release makes the ordinary close-catch roll easier and the close diving roll harder. An optional keeper setting puts ordinary wicketkeeper catches through the ordinary close-catch roll too. That option is off in this release.
- **Optional uneven bounce.** A fast ground ball that is about to transition to a roll can instead take a small hop. This option is off in this release.

### Running and decisions

- **Take an early bye.** A human batter can call for the first run once an untouched legal ball, wide or no-ball passes the striker and the striker is ready to run. A short opportunity can remain after the keeper takes or misses the ball. The release gives up to 750 ms from the later of striker readiness and the keeper outcome, capped at 1,500 ms from the keeper outcome.
- **The keeper can try for a run-out.** After a clean take, the keeper can break the bails with the ball in hand when close enough, or throw at the striker's stumps from farther back. Routine scoring waits while the batters are still running. Cricket 07 handles the wicket contact, crease checks, dismissal and scoring.
- **Batters run at their own speed.** The batter's fielding Speed rating now affects starts, running, turns, stops and dives or slides between the wickets. Faster players cover ground more quickly.
- **LBW uses two trajectory checks and one decision roll.** When the pitching and impact lines qualify, a projected stump hit on the first check gives a 95% chance of LBW. A hit only on the wider check gives 45%. A projected hit with rejected lines gives 1.5%. A projection that misses on both checks gives 0%. Leaving the ball waives the impact-line requirement. The pitching-line requirement and the game's eligibility rules, including the no-ball exclusion, still apply.

### Wicketkeeper and camera

- **Keeper position depends on bowling pace.** Starting depth and sideways position can be set independently for slow/spin, medium, and medium-fast/fast bowling. The release places the keeper 1 m, 8.5 m and 16 m behind the striker's stumps, respectively. The setup follows the batter's handedness and the bowling end.
- **Set batter and keeper visibility independently.** Behind Batsman and both handed Flip cameras can show each player anywhere from fully opaque to hidden during live play. Both players are opaque with this release's settings.

## Download and install

1. Open this repository’s **Releases** page and download `Cricket07FieldingFixes-1.24.zip` from the latest release.
2. Close Cricket 07. Install a compatible 32-bit ASI loader if your game does not already have one. The x86 Ultimate ASI Loader is one option.
3. Put `Cricket07FieldingFixes.asi` and `Cricket07FieldingFixes.ini` beside `Cricket07.exe`. Back up an existing Fielding Fixes INI before replacing it with the release settings.
4. Launch Cricket 07 and check `Cricket07FieldingFixes.log` beside the ASI for `APPLIED` or `NOT APPLIED`.

To uninstall, close the game and remove the ASI and INI.

## Compatibility

The plugin targets the stock 32-bit Windows `Cricket07.exe`. At startup it checks the executable layout and the original bytes at the sites required by the selected options. A different executable or an overlapping hook can cause the compatibility check to fail. The plugin applies its changes in memory. The game executable and data files stay intact on disk.

A few call sites are shared with other plugins, such as Cricket 07 Reborn's `RebornCore.asi`: the LBW tracking call and both umpire rolls, the two stump-contact tests, the ball-clock tick (early byes), the bounce response (uneven bounce) and the player draw (camera transparency). If another plugin's code already owns one of these calls, Fielding Fixes installs its hook in front and calls that plugin instead of the game function, so both work whatever the load order. The log has one `CHAINED` line per such site, naming the other module. Any other unexpected bytes still stop the installation and leave the game unchanged.

The reference stock executable has SHA-256 `d776dba0cc506b968f7d228e036cf42aeb4abe45a8d1ad0d7226cdebf91553a2`. To compare your copy, run this from the game folder.

```powershell
Get-FileHash -LiteralPath .\Cricket07.exe -Algorithm SHA256
```

## Build from source

Use PowerShell on Windows with Zig 0.15.2. The build uses Zig's C compiler to target `x86-windows-gnu` and needs the files in `src/`. Run this from the repository root with Zig on `PATH`.

```powershell
.\build.ps1
```

If Zig is outside `PATH`, supply its full path.

```powershell
.\build.ps1 -Zig 'C:\Tools\zig-x86_64-windows-0.15.2\zig.exe'
```

The script writes `dist\Cricket07FieldingFixes.asi` and copies the release INI into `dist\`. Copy both to your game folder to use the local build. To compile and run the offline fixtures as well, give the script the directory containing your stock game executable.

```powershell
.\build.ps1 -GameDirectory 'C:\Games\Cricket07'
```

Without Zig, an llvm-mingw `i686-w64-mingw32-clang.exe` also works.

```powershell
.\build.ps1 -Clang 'C:\Tools\llvm-mingw\bin\i686-w64-mingw32-clang.exe' -GameDirectory 'C:\Games\Cricket07'
```

The fixtures use a private in-memory copy of the executable and exercise the plugin without starting a match. They cover the default fixture configuration, disabled LBW, selective fielder reactions, calls already hooked by another plugin's module, and refusal of unknown bytes. The game executable and ASI loader are separate prerequisites for playing.

## For other plugins

The ASI exports a small, versioned C API. Find it with `GetModuleHandleW(L"Cricket07FieldingFixes.asi")` and `GetProcAddress`.

| Export | Signature | Returns |
| --- | --- | --- |
| `GetFieldingFixesApiVersion` | `DWORD __cdecl (void)` | `1` for this layout. |
| `GetFieldingFixesStatus` | `LONG __cdecl (void)` | `1` installed, `-1` refused, `0` not yet initialised. |
| `GetFieldingFixesLbwFixEnabled` | `BOOL __cdecl (void)` | Nonzero when the LBW decision fix is installed and active. |
| `FF_EvaluateLbw` | `int __cdecl (void *path, const float *impact, FF_LbwEvaluation *out)` | `1` when `*out` was filled, `0` otherwise. |

`FF_EvaluateLbw` gives the LBW geometry the Fielding Fixes umpire uses, for example for a ball-tracking review. Pass the same `path` and `impact` the game passes to its tracker `0x5D2C90` at `0x552A7D` (its first and fourth arguments). It runs the same tracker call and stump-contact passes as the umpire hook, but draws no random number and changes no match state. It always calls the game's tracker directly, never another plugin's hook at `0x552A7D`, so it is safe to call from inside such a hook. It returns `0` when the LBW fix is off, `out->size` is too small, or the line data is unavailable.

Set `out->size` before the call. Fields are only ever appended, so a newer caller may pass a larger structure: its size and tail are left untouched.

```c
typedef struct FF_LbwEvaluation {   /* all fields 4 bytes; offsets in hex */
    uint32_t size;          /* 00 in: sizeof(FF_LbwEvaluation) as the caller knows it (48 for v1) */
    uint32_t api_version;   /* 04 out: 1 */
    int32_t  contact_pass;  /* 08 0 none, 1 centre line (0 m ball), 2 only the 0.04 m ball */
    int32_t  pitching_ok;   /* 0C pitched at or beyond -0.11 m, signed toward off */
    int32_t  impact_ok;     /* 10 impact within +/-0.11 m (before the leave waiver) */
    int32_t  leaving;       /* 14 no shot offered: the impact line is waived */
    int32_t  lines_ok;      /* 18 pitching_ok && (impact_ok || leaving) */
    int32_t  bowling_end;   /* 1C +1 or -1 */
    int32_t  left_handed;   /* 20 1 for a left-handed striker */
    float    pitch_x;       /* 24 world x of the pitching point */
    float    impact_x;      /* 28 world x of the pad impact */
    float    chance;        /* 2C out probability the umpire would use */
} FF_LbwEvaluation;
```

## INI reference

Edit `Cricket07FieldingFixes.ini` beside the ASI and restart the game. Switches use `1` to enable and `0` to disable. **Release** is the value in the supplied INI. **Fallback** is the compiled value used when a key is missing. Keep the supplied INI to get the release tuning.

### `[FieldingFixes]`

| Setting | Release | Fallback | Effect and accepted values |
| --- | ---: | ---: | --- |
| `ReactionDelayEnabled` | `1` | `1` | Delays ordinary fielders and outfielder selection after bat contact. The keeper and fielders assigned `Slip01.anm` in formation XML can react during the delay. |
| `ReactionDelayMs` | `200` | `200` | Delay in whole milliseconds, from `0` to `2000`. |
| `LBWDecisionFix` | `1` | `1` | Enables the two-pass projection, line checks and single LBW decision roll. `0` uses the game’s original decision logic. |
| `LogLBWDecisions` | `1` | `1` | Logs the projection pass, line values, chance, draw and decision when the LBW fix evaluates contact. |
| `BatsmanRunningSpeedEnabled` | `1` | `1` | Scales between-wicket animation, movement timing and rate resets with each batter's decoded fielding Speed rating. |
| `BatsmanRunningBaseMultiplier` | `0.81` | `0.525` | Additive base in `multiplier = base + Speed / divisor`, from `0.1` to `2.0`. |
| `BatsmanRunningSpeedDivisor` | `500` | `200` | Divisor in that formula, from `100` to `1000`. With the release INI, Speed 100 gives `1.01×`, 80 gives `0.97×` and 60 gives `0.93×`. |
| `ExceptionalEffortAgilityFix` | `1` | `1` | Makes an exceptional effort eligible when the random roll is at most decoded Agility divided by 100. |
| `RawAgilityThresholdFix` | `1` | `1` | Corrects five impossible checks on the encoded six-bit Agility value so the intended decoded thresholds apply. |
| `AutomaticGroundDivesEnabled` | `1` | `1` | Allows four ground-dive actions as fallbacks when the scan finds no ordinary clean collection. |
| `AutomaticGroundDiveChance` | `0.20` | `0.50` | Probability per eligible fallback scan, from `0` to `1`. The candidate must still pass reach and eligibility checks. |
| `AutomaticGroundDiveReach` | `2.0` | `3.25` | Maximum mismatch between animation and ball contact accepted for a ground dive, from `1.0` to `6.0`. |
| `AutomaticGroundDiveMinimumAgility` | `80` | `70` | Minimum decoded Agility to try a fallback dive, a whole number from `1` to `100`. |
| `SpectacularCatchesEnabled` | `1` | `1` | Applies the configured selection weight to eligible spectacular catch candidates. |
| `SpectacularCatchWeight` | `1.5` | `2.0` | Relative candidate weight, from `1.0` to `4.0`. `1.0` uses the stock weight. Fractional weights add an extra candidate with the corresponding probability. |
| `MissedEffortThresholdsEnabled` | `1` | `1` | Enables independent Agility floors for dive and slide reactions after a miss. |
| `MissedDiveMinimumAgility` | `80` | `70` | Decoded Agility floor for a post-miss dive, a whole number from `1` to `100`. |
| `MissedSlideMinimumAgility` | `80` | `75` | Decoded Agility floor for a post-miss slide, a whole number from `1` to `100`. |
| `AccuracyOffsetFix` | `1` | `1` | Uses `(U − 0.5) × (150 − Accuracy) / 200` for the ordinary throw offset, where `U` is the game's uniform roll. The direct-target multiplier still applies. |
| `CollisionAccuracyOffsetFix` | `1` | `1` | Applies the same Accuracy relationship to the separate collision-recovery throw path. |
| `ArmStrengthDivisorEnabled` | `1` | `1` | Uses the configured divisor for the integer Arm Strength contribution to throws. |
| `ArmStrengthDivisor` | `8` | `5` | Whole-number divisor from `1` to `100`. Smaller values increase the contribution. `10` gives the stock contribution. |
| `UnevenBounceEnabled` | `0` | `1` | Allows a ground hop when the ball is about to roll and the magnitude of vertical speed is below `0.12 m/s`. |
| `UnevenBounceProbability` | `0.025` | `0.2` | One roll per qualifying contact, from `0` to `1`. `0.025` means 2.5% when enabled. |
| `UnevenBounceMinimumHorizontalSpeed` | `5.0` | `5.0` | Minimum horizontal speed to roll for a hop, from `0` to `100 m/s`. |
| `UnevenBounceHorizontalSpeedPercent` | `0.2` | `0.2` | Maximum fraction of horizontal speed added to the post-impact vertical speed, from `0` to `1`. Each successful roll samples a new fraction from zero up to the limit. `0.2` means up to 20%. |
| `LogContacts` | `0` | `0` | Logs the first bat contact that starts a reaction delay in each game session. |

LBW first checks the ball's centre path with a 0 m radius, then tests a 0.04 m radius if needed. The game’s stump geometry is used for both passes. The stored delivery target, signed toward the off side, must be at least `−0.11 m` for the pitching line to qualify. A played shot must also impact between `−0.11 m` and `+0.11 m`, inclusive. A leave waives the impact requirement. The game’s body-contact, shot eligibility and final award checks still apply, including the advance-down-the-pitch exclusion.

### `[KeeperPosition]`

All distances are in metres. Depth is measured behind the striker’s stumps. The lateral offset starts at middle stump, with positive values toward the off side and negative values toward the leg side. Positions mirror with the batter’s handedness and the bowling end.

| Setting | Release | Fallback | Effect and accepted values |
| --- | ---: | ---: | --- |
| `SlowDepthBehindStumps` | `1` | `0.98` | Depth for slow and spin bowling, `0` to `50 m`. |
| `SlowOffSideOffset` | `0.42` | `0.42` | Lateral offset for slow and spin bowling, `−10` to `10 m`. |
| `MediumDepthBehindStumps` | `8.5` | `5.98` | Depth for medium bowling, `0` to `50 m`. |
| `MediumOffSideOffset` | `0.52` | `0.52` | Lateral offset for medium bowling, `−10` to `10 m`. |
| `FastDepthBehindStumps` | `16` | `9.48` | Depth for medium-fast and fast bowling, `0` to `50 m`. |
| `FastOffSideOffset` | `0.52` | `0.52` | Lateral offset for medium-fast and fast bowling, `−10` to `10 m`. |

### `[CameraTransparency]`

These settings apply to the live Behind Batsman, Flip Left Handed and Flip Right Handed cameras. Use `-1` for stock rendering, `0` for opaque, `100` to hide the model, or a percentage in between for partial transparency.

| Setting | Release | Fallback | Effect |
| --- | ---: | ---: | --- |
| `BatterTransparency` | `0` | `-1` | Transparency of the striker. |
| `KeeperTransparency` | `0` | `-1` | Transparency of the wicketkeeper. |

### `[Catching]`

Each threshold adjustment accepts whole numbers from `−100` to `100`. Adding points makes the corresponding random roll easier to pass. The usual interception, animation and contact checks still apply.

| Setting | Release | Fallback | Effect |
| --- | ---: | ---: | --- |
| `OutfieldOrdinaryThresholdAdd` | `5` | `-5` | Adds points to the ordinary outfield threshold in both peak-height bands. |
| `OutfieldExceptionalThresholdAdd` | `-30` | `-30` | Adds points to the exceptional outfield threshold in both peak-height bands. |
| `DisableOutfield40mBypass` | `1` | `1` | Keeps the random outfield catch roll eligible beyond 40 m from pitch centre. `0` restores the distance bypass. |
| `CloseOrdinaryThresholdAdd` | `5` | `5` | Adds to Catching for ordinary close catches and for ordinary keeper catches when their roll is enabled. |
| `CloseDivingThresholdAdd` | `-25` | `-25` | Adds to Catching for diving close catches. |
| `DisableOrdinaryKeeperBypass` | `0` | `1` | `1` gives ordinary keeper catches the ordinary close-catch roll so random drops can occur. `0` uses the stock automatic pass for that roll. |
| `InvertHighCatchBonus` | `1` | `1` | For ordinary and exceptional outfield catches above 4 m, subtracts five points per full 4 m of predicted peak height. `0` restores the stock height bonus. |

### `[Running]`

| Setting | Release | Fallback | Effect and accepted values |
| --- | ---: | ---: | --- |
| `EarlyByesEnabled` | `1` | `1` | Opens the first human run on an untouched legal ball, wide or no-ball and enables the keeper’s run-out handoff. `0` uses the stock run gate. |
| `ByeWindowMs` | `750` | `750` | Decision window beginning at the later of striker readiness and the keeper's take or miss, from `0` to `60000 ms`. |
| `ByeHardLimitMs` | `1500` | `1500` | Cap on that opportunity measured from the keeper's take or miss, from `0` to `60000 ms`. |

Set either timer to `0` to allow the early opening only before the keeper outcome. On a committed bye, the keeper can use the held-ball bail break or a native throw. The throw aims near the centre of the striker’s wicket at `0.45 m` above its base, with the same Accuracy-dependent offset on both horizontal axes using the `4×` direct-throw multiplier. Run-outs use the game’s native crease and grounding checks, including its `0.25 m` grounding-height comparison. The log records wicket contact and the game’s grounding and run-out verdict, then the final dismissal code and runs.

## Reporting a problem

Include `Cricket07FieldingFixes.log`, the relevant INI settings, any other loaded plugins, and the delivery or fielding situation that reproduces the problem.
