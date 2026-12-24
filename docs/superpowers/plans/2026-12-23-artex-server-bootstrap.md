# ARTEX Server Bootstrap Implementation Plan (Plan 0)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Run ARTEX v0.7.2 on the sleeper over Tailscale, configured with all Mac Mini M6 llama-swap models as LLM profiles, verified end-to-end with a real task and approval flow.

**Architecture:** Full ARTEX Docker Compose stack (Postgres 16 + artex + artex-runner + sandbox images) under `/data/artex`, bound to the sleeper's Tailscale IP `100.105.91.3:8787`, UFW-limited to `tailscale0`. LLM requests go from the ARTEX container to the Mac M6 `100.111.188.117:11435` with bearer auth; nothing runs on the CPZ.

**Tech Stack:** Docker Compose, Go ARTEX v0.7.2 binary, PostgreSQL 16, Tailscale, UFW, curl, jq, ssh to `jakes-mac-mini`.

**Spec:** `docs/superpowers/specs/2026-12-23-artex-pocket-design.md`, `docs/RESEARCH.md`

## Global Constraints

- Never print, echo, or commit secrets (Postgres password, runner token, Mac LLM key, JWT). Use
  variable capture / file pipes; redact command output.
- Never print the Mac LLM key. Read it over SSH into an env/file only.
- Do not change the Mac llama-swap production config (Qwen4 pair stays 131072 ctx, q8_0 KV, MTP d1;
  matrix routing unchanged). Do not modify `qwen4-serve.sh`/`mac-llm-serve.sh`.
- Bind ARTEX to the Tailscale IP only; UFW source `100.64.0.0/10` / interface `tailscale0`.
- Explicit safety in API calls: `turbo: false`, `target_gate: true` unless a task explicitly tests otherwise.
- Smoke-target only an authorized target you control (sleeper-local HTTP server). No public targets.
- Do not commit or push anything inside the ARTEX checkout or the project unless Forest explicitly asks.
- Never run `cpz-publish` here.

---

### Task 1: Preflight checks

**Files:** none (read-only checks).

- [ ] **Step 1: Confirm host, resources, Docker, tailnet**

```bash
hostname; tailscale ip -4; df -h /data | tail -1; free -h | head -2
sudo -n docker info --format '{{.ServerVersion}}' 2>&1 | head -1
curl -s -o /dev/null -w 'mac_models=%{http_code}\n' http://100.111.188.117:11435/v1/models
```

Expected: Tailscale IP `100.105.91.3`; `/data` ≥ 50 GB free; Docker version printed; `mac_models=401`
(401 proves the endpoint is reachable and token-protected). If 000/timeout, stop and report Mac
reachability failure.

- [ ] **Step 2: Confirm Mac key file and models list without printing the key**

```bash
KEYLEN=$(ssh -o ConnectTimeout=8 jakes-mac-mini 'wc -c < "$HOME/Library/Application Support/com.forest/llm-api-key" | tr -d " "')
echo "key_bytes=$KEYLEN"
KEY=$(ssh jakes-mac-mini 'cat "$HOME/Library/Application Support/com.forest/llm-api-key"')
curl -s http://100.111.188.117:11435/v1/models -H "Authorization: Bearer $KEY" | jq -r '.data[].id' | sort
unset KEY
```

Expected: key_bytes=43; model ids include `qwen4`, `qwen4-uncensored`, `ornith-1.5`, `qwen3.8-27b`,
`gemma-4-26b`, `cyber-tiel-35b`, `qwen3.5-4b`, `nomic-embed-text`. Never echo `KEY`.

---

### Task 2: Checkout and configure ARTEX

**Files:**
- Create: `/data/artex/` checkout of `BaaRai/ARTEX` at `v0.7.2`
- Create: `/data/artex/.env` (mode 0600)

- [ ] **Step 1: Clone pinned release**

```bash
sudo mkdir -p /data/artex && sudo chown "$USER:$USER" /data/artex
git clone --depth 1 --branch v0.7.2 https://github.com/BaaRai/ARTEX.git /data/artex
cd /data/artex && git rev-parse --short HEAD && git describe --tags
```

Expected: tag `v0.7.2`.

- [ ] **Step 2: Write `.env` with generated secrets (no echo to terminal history in shared logs)**

```bash
cd /data/artex
cp .env.example .env
PGPW=$(openssl rand -hex 24)
RUNTOK=$(openssl rand -hex 24)
python3 - "$PGPW" "$RUNTOK" <<'PY'
import sys, pathlib, re
pgpw, runtok = sys.argv[1], sys.argv[2]
p = pathlib.Path('/data/artex/.env')
s = p.read_text()
def setv(s, k, v):
    if re.search(rf'^{k}=.*$', s, flags=re.M):
        return re.sub(rf'^{k}=.*$', f'{k}={v}', s, flags=re.M)
    return s + f'\n{k}={v}\n'
s = setv(s, 'POSTGRES_PASSWORD', pgpw)
s = setv(s, 'ARTEX_RUNNER_TOKEN', runtok)
s = setv(s, 'ARTEX_BIND_ADDR', '100.105.91.3')
s = setv(s, 'ARTEX_VERSION', '0.7.2')
s = setv(s, 'ARTEX_LLM_PRIVATE_ENDPOINTS', '100.111.188.117:11435')
s = setv(s, 'ARTEX_UPDATE_CHECK', '0')
p.write_text(s)
p.chmod(0o600)
print('env written; mode', oct(p.stat().st_mode & 0o777))
PY
unset PGPW RUNTOK
```

Expected: `env written; mode 0o600`. Do not `cat .env`.

- [ ] **Step 3: Verify compose config resolves**

```bash
cd /data/artex && sudo docker compose config -q && echo COMPOSE_OK
```

Expected: `COMPOSE_OK` (missing required vars would fail here).

---

### Task 3: Build images and start the stack

**Files:** none (Docker state under `/data/artex/data`).

- [ ] **Step 1: Build all four images (can take several minutes; heavy disk)**

```bash
cd /data/artex
sudo docker compose build artex artex-runner
sudo docker compose --profile build-only build artex-worker artex-egress-proxy
```

Expected: four images built (`artex:local`, `artex-runner:local`, `artex-worker:local`,
`artex-egress-proxy:local`). If the worker image fails for missing packages, capture the last 50
lines and report; do not trim packages from the Dockerfile.

- [ ] **Step 2: Start and verify health**

```bash
cd /data/artex && sudo docker compose up -d
sleep 5
curl -s http://100.105.91.3:8787/api/health | jq .
curl -s http://100.105.91.3:8787/api/ready
sudo docker compose ps
```

Expected: health `ok:true`, version `0.7.2` (or `v0.7.2`), isolation `isolated`; ready 200; postgres,
artex, runner Up. If `isolated` is `degraded`, stop and diagnose (Docker Desktop-only issue should not
apply on Linux).

---

### Task 4: Tailnet firewall and binding

**Files:** none.

- [ ] **Step 1: Allow 8787 from tailnet only and verify**

```bash
sudo -n ufw allow in on tailscale0 to any port 8787 proto tcp comment 'ARTEX from tailnet'
sudo -n ufw status | grep 8787
```

Expected: rule present for `on tailscale0` from `Anywhere` (interface-scoped; only tailnet traffic
arrives on `tailscale0`). Confirm no rule allows 8787 on other interfaces.

---

### Task 5: First-run setup and operator token

**Files:**
- Create: `/data/artex/.operator-token` (0600), script `scripts/artex-api.sh` in project later.

- [ ] **Step 1: Read the setup token and initialize the admin password**

```bash
cd /data/artex
SETUP=$(sudo docker compose logs artex | sed -n 's/.*Setup token: *\([A-Za-z0-9_-]*\).*/\1/p' | tail -1)
[ -n "$SETUP" ] || { echo "setup token not found; check logs"; exit 1; }
# Password is supplied by Forest interactively; it is never written to disk or logs.
read -rsp 'ARTEX admin password (12-72 bytes): ' ARTEX_PW; echo
curl -s -X POST http://100.105.91.3:8787/api/auth/init \
  -H 'Content-Type: application/json' \
  -d "$(jq -n --arg p "$ARTEX_PW" --arg s "$SETUP" '{password:$p,setup_token:$s}')" | jq .
unset SETUP
```

Expected: `{"token":"<jwt>"}`; no token body printed to logs. Store the password in Forest's password
manager; the CPZ never stores it. (`unset ARTEX_PW` after login step.)

- [ ] **Step 2: Log in and save the operator token 0600**

```bash
curl -s -X POST http://100.105.91.3:8787/api/auth/login \
  -H 'Content-Type: application/json' \
  -d "$(jq -n --arg u ARTEX --arg p "$ARTEX_PW" '{username:$u,password:$p}')" \
  | jq -r .token > /data/artex/.operator-token
chmod 600 /data/artex/.operator-token
unset ARTEX_PW
TOKEN=$(cat /data/artex/.operator-token)
curl -s http://100.105.91.3:8787/api/me -H "Authorization: Bearer $TOKEN" | jq -c .
```

Expected: `me` JSON for user `ARTEX` (the seeded break-glass account; login is case-insensitive). Never print `$TOKEN`.

---

### Task 6: Configure LLM profiles for all Mac M6 models

**Files:**
- Temporary script: `/data/artex/scripts/set-mac-profiles.sh` (0600; contains no key; reads key into a
  variable via ssh, posts profiles, unsets). Keep out of git.

- [ ] **Step 1: Create profiles via `POST /api/llm/profiles`**

Profile table (see RESEARCH §3): format `openai`, base_url `http://100.111.188.117:11435/v1`,
api_key = Mac bearer key, `streaming: true`, `max_tokens: 0`, `request_timeout_seconds: 900`
(compensate `-np 1` queueing), `rate_per_second: 0`, `rate_per_minute: 0`.

```bash
cat > /data/artex/scripts/set-mac-profiles.sh <<'SH'
#!/usr/bin/env bash
set -euo pipefail
BASE=http://100.105.91.3:8787
TOKEN=$(cat /data/artex/.operator-token)
KEY=$(ssh jakes-mac-mini 'cat "$HOME/Library/Application Support/com.forest/llm-api-key"')
post() { curl -sS -X POST "$BASE$1" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' -d "$2"; }
mk() { # name model ctx effort pool_exclude
  jq -n --arg name "$1" --arg model "$2" --argjson ctx "$3" --arg eff "$4" --argjson ex "$5" \
    --arg key "$KEY" '{
      name:$name, format:"openai", model:$model,
      base_url:"http://100.111.188.117:11435/v1", api_key:$key,
      context_window_k:$ctx, thinking_type:"", reasoning_effort:$eff,
      streaming:true, max_tokens:0, max_tokens_field:"",
      request_timeout_seconds:900, rate_per_second:0, rate_per_minute:0,
      priority:0, pool_exclude:$ex
    }'
}
post /api/llm/profiles "$(mk mac-qwen4-uncensored qwen4-uncensored 120 low false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-qwen4 qwen4 120 low false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-ornith-1.5 ornith-1.5 180 '' false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-qwen3.8-27b qwen3.8-27b 240 low false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-gemma-4-26b gemma-4-26b 240 '' false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-cyber-tiel-35b cyber-tiel-35b 240 '' false)" | jq -c '{id,name}'
post /api/llm/profiles "$(mk mac-qwen3.5-4b qwen3.5-4b 14 '' true)" | jq -c '{id,name}'
unset KEY
SH
chmod 700 /data/artex/scripts/set-mac-profiles.sh
/data/artex/scripts/set-mac-profiles.sh
```

Expected: seven `{id,name}` lines. If a save fails, print the response (never the key) and fix
validation (e.g., field names) before retrying. Do not edit an existing profile blindly — check
`GET /api/llm/profiles` first and PUT/POST with `id` for updates.

- [ ] **Step 2: Test each profile with a real generation (`POST /api/llm/test`)**

```bash
BASE=http://100.105.91.3:8787; TOKEN=$(cat /data/artex/.operator-token)
KEY=$(ssh jakes-mac-mini 'cat "$HOME/Library/Application Support/com.forest/llm-api-key"')
for spec in "qwen4-uncensored:low" "qwen4:low" "ornith-1.5:" "qwen3.8-27b:low" "gemma-4-26b:" "cyber-tiel-35b:" "qwen3.5-4b:"; do
  model=${spec%%:*}; eff=${spec#*:}
  curl -sS -X POST "$BASE/api/llm/test" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' \
    -d "$(jq -n --arg model "$model" --arg eff "$eff" --arg key "$KEY" '{provider:"openai",model:$model,base_url:"http://100.111.188.117:11435/v1",api_key:$key,thinking_type:"",reasoning_effort:$eff,streaming:true}')" \
    | jq -c --arg m "$model" '{model:$m,ok,error,latency_ms,reply:(.reply // "" | .[0:40])}'
done
unset KEY
```

Expected: `ok:true` for every profile and a non-empty reply. Known risks: a 400 about
`reasoning_effort` (drop/adjust effort), unsupported `thinking` field (leave `thinking_type` empty),
or a reload delay on first request. Record the exact working combination per model in
`/data/artex/DEPLOY-NOTES.md`.

- [ ] **Step 3: Set default profile, settings, and verify**

```bash
BASE=http://100.105.91.3:8787; TOKEN=$(cat /data/artex/.operator-token)
PROFILES=$(curl -s "$BASE/api/llm/profiles" -H "Authorization: Bearer $TOKEN")
DEFAULT_ID=$(echo "$PROFILES" | jq -r '.profiles[] | select(.name=="mac-cyber-tiel-35b") | .id' | head -1)
curl -sS -X POST "$BASE/api/llm/profiles/active" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' -d "{\"id\":$DEFAULT_ID}" | jq -c .
curl -sS -X PUT "$BASE/api/settings" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' \
  -d '{"workers":1,"traffic_capture":true,"agent_traffic_binding":true,"llm_record":true,"llm_pool_enabled":false}' | jq -c '{workers,traffic_capture,agent_traffic_binding,llm_record,llm_pool_enabled}'
curl -s "$BASE/api/llm/pool" -H "Authorization: Bearer $TOKEN" | jq -c '{enabled,chain:[.chain[]|{name,model,is_default}]}'
```

Expected: active profile name `mac-cyber-tiel-35b` (or qwen4-uncensored if chosen), workers 1,
capture+binding on. If `POST /active` expects a different field, inspect the response and adapt.

---

### Task 7: End-to-end smoke test (approval gate + activity + model)

**Files:** temporary local target; cleanup at the end.

> **Sandbox egress trap:** ARTEX's per-task egress proxy **always denies `100.64.0.0/10`**
> (all Tailscale IPs) regardless of scope (`docs/SANDBOX.md` lines 40–50, `sandbox/policy.go:28`).
> Workers cannot reach `100.105.91.3` or `100.111.188.117`. LAN hosts (e.g. `192.168.4.34`) are
> reachable when a scope entry covers them. Do **not** use a Tailscale IP as the smoke target.

- [ ] **Step 1: Start a temporary HTTP target on the Mac's LAN IP (`192.168.4.34`)**

Prefer the Mac's LAN address (python3 3.9.6 verified). If macOS firewall blocks it, ask Forest to
approve an alternative LAN host, or `http://example.com` as a benign public smoke target with
explicit approval; never pick an unapproved third-party target.

```bash
ssh jakes-mac-mini 'mkdir -p /tmp/artex-smoke && printf "<html><title>ARTEX smoke</title><body>ok</body></html>" > /tmp/artex-smoke/index.html && (cd /tmp/artex-smoke && nohup python3 -m http.server 8088 --bind 0.0.0.0 >/tmp/artex-smoke/http.log 2>&1 &)'
sleep 1
curl -s --max-time 5 -o /dev/null -w 'target_from_sleeper=%{http_code}\n' http://192.168.4.34:8088/
```

Expected: `target_from_sleeper=200` (if 000, diagnose firewall/route before creating a task).

- [ ] **Step 2: Create a scoped, non-turbo, target-gated task via API**

```bash
BASE=http://100.105.91.3:8787; TOKEN=$(cat /data/artex/.operator-token)
PROF=$(curl -s "$BASE/api/llm/profiles" -H "Authorization: Bearer $TOKEN" | jq -r '.profiles[] | select(.name=="mac-cyber-tiel-35b") | .id' | head -1)
TASK=$(curl -sS -X POST "$BASE/api/tasks" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' \
  -d "$(jq -n --argjson p "$PROF" '{name:"CPZ smoke",description:"Fetch the smoke page and report what it is",goal:"Inspect http://192.168.4.34:8088/ within scope and report observed facts",llm_profile_ids:[$p],llm_rotate:false,timeout_seconds:600,seed_first_intent:true,coverage_enabled:true,task_mode:"goal",target_gate:true,turbo:false}')")
echo "$TASK" | jq -c '{id,name,status,turbo,target_gate,llm_profile_ids}'
TASK_ID=$(echo "$TASK" | jq -r .id)
curl -sS -X POST "$BASE/api/tasks/$TASK_ID/scope" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' \
  -d '{"kind":"ip","value":"192.168.4.34","reason":"local smoke target"}' | jq -c .
echo "$TASK_ID" > /tmp/artex-smoke/task_id
```

Expected: status running/queued, `turbo:false`, `target_gate:true`.

- [ ] **Step 3: Observe approval and activity, approve once**

```bash
BASE=http://100.105.91.3:8787; TOKEN=$(cat /data/artex/.operator-token); TASK_ID=$(cat /tmp/artex-smoke/task_id)
for i in $(seq 1 30); do
  P=$(curl -s "$BASE/api/intercept/pending" -H "Authorization: Bearer $TOKEN")
  N=$(echo "$P" | jq --arg t "$TASK_ID" '[.pending[]|select(.task_id==$t)]|length')
  [ "$N" -gt 0 ] && break
  sleep 5
done
echo "$P" | jq --arg t "$TASK_ID" '[.pending[]|select(.task_id==$t)|{id,agent_name,tool_name,risk,reason}]'
PID=$(echo "$P" | jq -r --arg t "$TASK_ID" '[.pending[]|select(.task_id==$t)][0].id')
curl -sS -X POST "$BASE/api/intercept/pending/$PID/decide" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' \
  -d '{"decision":"allowed","allow_egress":true}' | jq -c .
```

Expected: one or more pending rows (tool call and/or target). Approving with `allow_egress:true` also
adds scope/pins; if the response reports `egress_error`, add scope separately and approve again.
If no pending row appears (task stalled), inspect activity and LLM records for the real cause.

- [ ] **Step 4: Verify activity, LLM usage, report; then clean up**

```bash
BASE=http://100.105.91.3:8787; TOKEN=$(cat /data/artex/.operator-token); TASK_ID=$(cat /tmp/artex-smoke/task_id)
curl -s "$BASE/api/exploration/activity?task=$TASK_ID&limit=20" -H "Authorization: Bearer $TOKEN" | jq -c '{n:(.items|length),last:(.items[-3:]|map({id,kind,session,text:(.text//""|.[0:80])}))}'
curl -s "$BASE/api/tasks/$TASK_ID" -H "Authorization: Bearer $TOKEN" | jq -c '{status,goals_total,goals_met,tokens,llm_failover_state}'
curl -s "$BASE/api/llm/records?task=$TASK_ID" -H "Authorization: Bearer $TOKEN" | jq -c 'if type=="array" then {records:length} else {keys:(keys)} end' 2>/dev/null || true
curl -s "$BASE/api/report?task=$TASK_ID" -H "Authorization: Bearer $TOKEN" | head -20
# cleanup: pause/delete task and stop target
curl -sS -X DELETE "$BASE/api/tasks/$TASK_ID" -H "Authorization: Bearer $TOKEN" -H 'Content-Type: application/json' -d '{"delete_assets":false,"delete_traffic":false,"delete_files":true,"delete_findings":false}' | jq -c . || true
ssh jakes-mac-mini 'pkill -f "http.server 8088" || true; rm -rf /tmp/artex-smoke' || true
```

Expected: activity items include planner/worker/model steps; tokens > 0; report text non-empty.
Record failures with exact activity/LLM error text; fix profile/settings before declaring Phase 0 done.

---

### Task 8: Deployment notes and verification gate

**Files:**
- Create: `/data/artex/DEPLOY-NOTES.md` (no secret values; paths only)

- [ ] **Step 1: Write notes**

Document: ARTEX tag, compose dir, bind address, UFW rule, container names, image tags, health
commands, setup-token/log command, token location `/data/artex/.operator-token` (0600), LLM profile
names/model/ctx/effort working values, settings (`workers=1`, capture/binding/llm_record), smoke-test
result, known risks, how to restart (`sudo docker compose restart artex`), how to validate config
(validate with `docker compose config -q` and `curl /api/health`).

- [ ] **Step 2: Verify persistence**

```bash
cd /data/artex && sudo docker compose ps
curl -s http://100.105.91.3:8787/api/health | jq -c '{ok,version,isolation}'
curl -s http://100.105.91.3:8787/api/skills -H "Authorization: Bearer $(cat /data/artex/.operator-token)" | jq -r '.. | objects | select(.name?=="rea") | .name' | head -3
```

Expected: all services Up (restart policy survives reboot); health ok; `rea` skill listed.

**Phase 0 exit gate:** health/ready OK over Tailscale; all 7 profiles `ok:true` on `/api/llm/test`;
smoke task ran with approval + live activity + tokens; notes written; secrets not in any output.
