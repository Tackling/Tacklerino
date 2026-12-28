const CORS_HEADERS = {
    "Access-Control-Allow-Headers": "Authorization, Content-Type",
    "Access-Control-Allow-Methods": "GET, PUT, DELETE, OPTIONS",
    "Access-Control-Allow-Origin": "*",
    "Access-Control-Max-Age": "86400",
};

function json(data, status = 200, extraHeaders = {}) {
    return new Response(JSON.stringify(data), {
        status,
        headers: {
            ...CORS_HEADERS,
            "Cache-Control": "no-store",
            "Content-Type": "application/json; charset=utf-8",
            ...extraHeaders,
        },
    });
}

function validCosmeticID(value) {
    return value === null ||
        (typeof value === "string" &&
            value.length > 0 &&
            value.length <= 64 &&
            /^[A-Za-z0-9_-]+$/.test(value));
}

function validTwitchUserID(value) {
    return typeof value === "string" && /^[0-9]{1,32}$/.test(value);
}

async function validateTwitchToken(request) {
    const authorization = request.headers.get("Authorization") ?? "";
    const match = /^Bearer ([^\s]+)$/i.exec(authorization);
    if (!match || match[1].length > 4096) {
        return null;
    }

    // The token is used only for this validation request. Never log or store it.
    const response = await fetch(
        "https://id.twitch.tv/oauth2/validate",
        {
            headers: {Authorization: `OAuth ${match[1]}`},
        },
    );
    if (!response.ok) {
        return null;
    }

    const identity = await response.json();
    return validTwitchUserID(identity.user_id) ? identity.user_id : null;
}

async function getCosmetics(request, env) {
    const params = new URL(request.url).searchParams;
    const suppliedIDs = params.getAll("user_id").flatMap((value) => value.split(","));
    const userIDs = [...new Set(suppliedIDs.map((id) => id.trim()))];
    if (userIDs.length === 0 || userIDs.length > 100 ||
        userIDs.some((id) => !validTwitchUserID(id))) {
        return json({error: "Provide between 1 and 100 valid user_id values."}, 400);
    }

    const placeholders = userIDs.map(() => "?").join(", ");
    const result = await env.DB.prepare(
        `SELECT twitch_user_id, paint_id, badge_id, updated_at
         FROM shared_cosmetics
         WHERE twitch_user_id IN (${placeholders})`,
    ).bind(...userIDs).all();

    return json({cosmetics: result.results ?? []}, 200, {
        "Cache-Control": "public, max-age=15",
    });
}

async function saveMyCosmetics(request, env) {
    let twitchUserID;
    try {
        twitchUserID = await validateTwitchToken(request);
    } catch {
        return json({error: "Could not validate the Twitch login."}, 502);
    }
    if (!twitchUserID) {
        return json({error: "A valid Twitch login is required."}, 401);
    }

    const contentLength = Number(request.headers.get("Content-Length") ?? 0);
    if (contentLength > 4096) {
        return json({error: "Request body is too large."}, 413);
    }

    let body;
    try {
        body = await request.json();
    } catch {
        return json({error: "Expected a JSON request body."}, 400);
    }

    const paintID = body?.paintId ?? null;
    const badgeID = body?.badgeId ?? null;
    if (!validCosmeticID(paintID) || !validCosmeticID(badgeID)) {
        return json({error: "Invalid paintId or badgeId."}, 400);
    }

    if (paintID === null && badgeID === null) {
        await env.DB.prepare(
            "DELETE FROM shared_cosmetics WHERE twitch_user_id = ?",
        ).bind(twitchUserID).run();
        return json({ok: true, deleted: true});
    }

    await env.DB.prepare(
        `INSERT INTO shared_cosmetics (twitch_user_id, paint_id, badge_id)
         VALUES (?, ?, ?)
         ON CONFLICT(twitch_user_id) DO UPDATE SET
             paint_id = excluded.paint_id,
             badge_id = excluded.badge_id,
             updated_at = strftime('%Y-%m-%dT%H:%M:%fZ', 'now')`,
    ).bind(twitchUserID, paintID, badgeID).run();

    return json({ok: true, twitchUserID, paintId: paintID, badgeId: badgeID});
}

export default {
    async fetch(request, env) {
        if (request.method === "OPTIONS") {
            return new Response(null, {status: 204, headers: CORS_HEADERS});
        }

        const url = new URL(request.url);
        if (request.method === "GET" && url.pathname === "/health") {
            return json({ok: true});
        }
        if (request.method === "GET" && url.pathname === "/v1/cosmetics") {
            return getCosmetics(request, env);
        }
        if (request.method === "PUT" && url.pathname === "/v1/me/cosmetics") {
            return saveMyCosmetics(request, env);
        }
        if (request.method === "DELETE" && url.pathname === "/v1/me/cosmetics") {
            return saveMyCosmetics(
                new Request(request, {
                    method: "PUT",
                    body: JSON.stringify({paintId: null, badgeId: null}),
                }),
                env,
            );
        }
        return json({error: "Not found."}, 404);
    },
};
