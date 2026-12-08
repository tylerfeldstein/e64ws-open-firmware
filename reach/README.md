# Reaching the grinder

Two ways in, one for each system. `install.sh` uses both: `stock.py` while the grinder runs the stock firmware, `ours.sh` once ours is up in slot B.

| Path | Reaches | How |
|---|---|---|
| `stock.py` | The **stock system** | Its web login's flaw, below. Runs a script as root |
| `ours.sh` | **Our system**, booted in B beside the stock system | SSH with your key, `~/.config/coffee/grinder-key` |
| `proof/` | Nothing: the flaw shown off line | The vendor's own `checkLogin.php` in a container with no network |
| `test.sh`, `test/grinder.py` | Nothing: `stock.py` checked | A made-up stock grinder on this computer |

Once ours runs alone, after the replacement, it is reached as the guide's [using chapter](../guide/06-operate-and-recover.md) says: the web app, the API, and SSH with your key.

## The stock web login's flaw

`checkLogin()` in the stock application's `www/checkLogin.php` runs before any sign-in, through `POST /rest_api/login` on port 443. It builds a shell command around the role it is given, without escaping it `[firmware]`:

```php
$userRoleKey = "Role.$userRole.LoginData";
$query = "select settings.value from settings where settings.key=\"$userRoleKey\";";
exec( "sudo /usr/bin/sqlite3 $dbFile -csv -header -separator \";\" '$query'", $output, $returnVal );
```

A role with a single quote in it ends the command that was meant and starts another. The web server runs as `www-data`, and the stock `/etc/sudoers` lets `www-data` run anything with no password (`www-data ALL=(ALL) NOPASSWD: ALL`) `[firmware]`, so what follows the quote runs as root.

- It is in the vendor's `V01.14-2` and `V01.16` build 24 `[firmware]`, and was used on my grinder, on `V01.16` build 24, on 2026-11-24 `[live]`. A later version may have it mended: `proof/run.sh` says, on your copy of the vendor's package.
- It is known outside this project: other tools for this grinder use the same door `[community]`.

**It is for the grinder you own.** The flaw gives root on any grinder whose port 443 you can reach, which is the maker's mistake and the grinder owner's to know about. Use it on your own.

## `stock.py`: run a script as root

```sh
python3 -I reach/stock.py --show --host <address> --command 'id'          # prints what would be sent; sends nothing
python3 -I reach/stock.py --approved --host <address> --command 'id; uname -a'
python3 -I reach/stock.py --approved --host <address> < script.sh
```

The script, wrapped in base64, goes through the flaw as the login's role field and runs with `sudo`. The login's reply carries no output, so the wrapper on the grinder posts the script's output back to this computer, which the grinder has to be able to reach: the same network, with no isolation between clients, and no firewall in the way of the answer. The address it posts to is this computer's on the way to the grinder, or `--listener ADDRESS:PORT`.

| Option | What |
|---|---|
| `--host ADDRESS` | The grinder. `COFFEE_GRINDER` in `install.sh` names it |
| `--approved` | You own this grinder and approve this script on it. Without it nothing is sent |
| `--command LINE` | One shell line; without it the script is read from standard input |
| `--timeout S` | Seconds waited for the output, 60 by default, at most 300. Never longer |
| `--show` | Print the request, send nothing |
| `--listener ADDRESS:PORT`, `--port N` | Where the grinder posts back to (443, the stock interface's HTTPS port, is asked) |

- A script is at most 6,000 bytes, well above what a shell command line takes on the grinder.
- The output comes back **as it is, secrets included**: read a file with care.
- The exit status is the script's: 0 when its output ends in `--- exit 0 ---`, else 1. No output within the timeout, or a script that would not fit, also ends it with 1, and say why.
- On a grinder that runs our firmware nothing happens: our web app answers every path with its page, and `stock.py` says so and waits out the timeout.

## `ours.sh`: run a script on our system, in B

```sh
sh reach/ours.sh 'a shell script'      # as root; at most COFFEE_SECONDS (60, at most 300)
sh reach/ours.sh --put FILE            # copies FILE to /tmp on the grinder, executable, and says its sum
```

The key is `~/.config/coffee/grinder-key`, the one whose public half the image was built with (the guide's [building chapter](../guide/02-build.md)). The grinder's host key is accepted at the first connection and kept in `~/.config/coffee/grinder-known-hosts` from then on. `COFFEE_GRINDER` names another address.

## The proof, off line

```sh
sh reach/proof/run.sh <the stock application partition>
```

The vendor's unmodified `checkLogin.php` runs in a throwaway PHP container with `exec()` replaced by a stub that only records the command. The recorded command is then played to a shell in that container, where `sudo` and `sqlite3` do not exist and the network is off. A role with no quote in it must leave no marker, and a role with one must: the first is the case that must fail, and the exit status says which way it went. The application partition is the vendor's, so it is in no repository: download the package from the vendor and explode it yourself. `[bench]` It holds on the vendor's `V01.16` build 24.

## The check

```sh
sh reach/test.sh
```

`stock.py` against a made-up stock grinder on this computer (`test/grinder.py`), whose login runs what the role field lets in, as the vendor's `checkLogin.php` does, with `sudo` left out. It tries: no `--approved`, no script, a script too long, a timeout past its bound, `--show` with nothing sent, a script's output coming back with its exit status, one from standard input, one that fails (which `stock.py` must report as a failure), a grinder that does not answer (refused within the bound), and that the made-up grinder was asked exactly three logins, so nothing else was sent. `[bench]`
