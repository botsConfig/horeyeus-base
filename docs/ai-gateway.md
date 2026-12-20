# Prowseir AI gateway contract (for the horeyeus board)

The desktop browser (`src/ai_providers.hpp`, `src/ai_service.hpp`, `src/debug_log.hpp`) already speaks this contract.
The Worker routes are NOT built yet. Until they exist, Subscription mode shows "Could not reach the subscription service".

Why a gateway: Anthropic's Admin API cannot create API keys (Console only) and per-key spend limits are Enterprise-only.
So the Worker holds ONE Anthropic key, gives each paying user a revocable token `hya_...`, and meters cost itself.

## Price and caps (owner decision)
- Subscription $20/month, paid in Solana. Set Worker env `SOLANA_MERCHANT_WALLET=8o6yGYjsULb2Lo4FrJg1uGYbSfZkedczpSMcXxzfzoRk`
  (read by `website/functions/api/solana.js`). The wallet is deliberately not in the browser binary.
- Cost caps per user, at most one third of the price, all in micro-USD of real Anthropic cost:
  month 6 670 000, week 1 540 000, 5-hour 510 000.
- Pay-as-you-go: when a cap is hit and the user has a balance (`api/ai.js`, micro-USD), keep serving and debit the balance.
  When there is no balance, answer 429.
- The Worker fixes model `claude-sonnet-5-5` and `output_config.effort: "medium"`; the browser sends neither on this route.

## Routes (all JSON, HTTPS, origin = account origin, default https://horeyeus.com)
1. `POST /api/ai/token` — `authorization: Bearer <account session token>`, body `{}`.
   Needs an active subscription. 200 `{"token":"hya_<random>"}`. 402/403 = no subscription. Issue one token per account;
   issuing again replaces the old one. Store only a hash.
2. `POST /api/ai/revoke` — `authorization: Bearer hya_...`. Deletes the token. 200 on success or if already gone.
3. `POST /api/ai/claude` — `authorization: Bearer hya_...`, body = an Anthropic Messages request (`messages`, `system`, `tools`,
   `max_tokens`). Forward to `https://api.anthropic.com/v1/messages` with the server key and `anthropic-version: 2026-10-21`,
   overwrite `model`/`output_config`, clamp `max_tokens`, no streaming. Return Anthropic's JSON unchanged, plus headers
   (micro-USD, epoch seconds): `x-hyai-5h-used|cap|reset`, `x-hyai-week-used|cap|reset`, `x-hyai-month-used|cap`.
   Cap hit: HTTP 429 `{"error":"cap","window":"5h|week|month","reset":<epoch>}`. Bad token: 401.
4. `POST /api/debuglog` — body `{"v":1,"app":"<version>","os":"linux|macos|windows|android","reason":"crash|ai-error|manual","log":"<text>"}`.
   Already redacted client-side. Max 48 KB, rate limit per IP, store short-lived (e.g. KV with 14-day TTL). No account needed.
5. Page `/prowseir-ai` — where the browser's "Subscribe" button points: sign in, pay in Solana, see usage.

## Rules
- Never log request bodies. The user's chat is not stored.
- Never return the Anthropic key or any `x-api-key` header.
- Rate limit `/api/ai/claude` per token.
