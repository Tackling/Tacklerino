# FreeTV cosmetics API

This Cloudflare Worker stores each Twitch user's shared local 7TV paint and
badge selection. It stores cosmetic IDs only; clients load the public 7TV
catalog and render the selected cosmetics themselves.

## D1 setup

The production D1 database is `freetv-cosmetics`, bound as `DB`. Apply the
migration before deploying the API:

```sh
npx wrangler d1 migrations apply freetv-cosmetics --remote
```

## API

- `GET /health` returns a basic health response.
- `GET /v1/cosmetics?user_id=123&user_id=456` returns shared selections for up
  to 100 Twitch user IDs.
- `PUT /v1/me/cosmetics` validates the caller's existing Twitch OAuth token
  with Twitch, then saves `paintId` and `badgeId` for the ID returned by Twitch.
- `DELETE /v1/me/cosmetics` validates the same token and removes that user's
  shared selection.

The access token is passed to Twitch for validation and is never written to
D1 or logged by this Worker. Save requests do not accept a target user ID, so
the caller can only update the account represented by their validated token.

## Deploy

The `wrangler.jsonc` file includes the production D1 binding and custom domain
`freetv.tackling.cc`. From this directory, run:

```sh
npx wrangler deploy
```
