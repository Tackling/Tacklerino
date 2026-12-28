import assert from "node:assert/strict";
import test from "node:test";

import worker from "../src/index.js";

function fakeDatabase({rows = []} = {}) {
    const calls = [];
    return {
        calls,
        prepare(query) {
            const call = {query, values: []};
            calls.push(call);
            return {
                bind(...values) {
                    call.values = values;
                    return {
                        all: async () => ({results: rows}),
                        run: async () => ({success: true}),
                    };
                },
            };
        },
    };
}

test("requires valid Twitch user IDs for shared lookup", async () => {
    const response = await worker.fetch(
        new Request("https://freetv.tackling.cc/v1/cosmetics?user_id=abc"),
        {DB: fakeDatabase()},
    );

    assert.equal(response.status, 400);
});

test("reads only requested users from D1", async () => {
    const db = fakeDatabase({
        rows: [{twitch_user_id: "123", paint_id: "paint-1", badge_id: null}],
    });
    const response = await worker.fetch(
        new Request(
            "https://freetv.tackling.cc/v1/cosmetics?user_id=123&user_id=456",
        ),
        {DB: db},
    );

    assert.equal(response.status, 200);
    assert.match(db.calls[0].query, /WHERE twitch_user_id IN \(\?, \?\)/);
    assert.deepEqual(db.calls[0].values, ["123", "456"]);
    assert.deepEqual((await response.json()).cosmetics, [
        {twitch_user_id: "123", paint_id: "paint-1", badge_id: null},
    ]);
});

test("writes only to the identity returned by Twitch validation", async (context) => {
    const originalFetch = globalThis.fetch;
    context.after(() => {
        globalThis.fetch = originalFetch;
    });
    let validationAuthorization;
    globalThis.fetch = async (_url, options) => {
        validationAuthorization = options.headers.Authorization;
        return Response.json({user_id: "987654", login: "paintowner"});
    };

    const db = fakeDatabase();
    const request = new Request(
        "https://freetv.tackling.cc/v1/me/cosmetics",
        {
            method: "PUT",
            headers: {
                Authorization: "Bearer test-token",
                "Content-Type": "application/json",
            },
            body: JSON.stringify({paintId: "paint-1", badgeId: "badge-2"}),
        },
    );
    const response = await worker.fetch(request, {DB: db});

    assert.equal(response.status, 200);
    assert.equal(validationAuthorization, "OAuth test-token");
    assert.deepEqual(db.calls[0].values, ["987654", "paint-1", "badge-2"]);
});

test("rejects invalid Twitch tokens without writing to D1", async (context) => {
    const originalFetch = globalThis.fetch;
    context.after(() => {
        globalThis.fetch = originalFetch;
    });
    globalThis.fetch = async () => new Response(null, {status: 401});

    const db = fakeDatabase();
    const response = await worker.fetch(
        new Request("https://freetv.tackling.cc/v1/me/cosmetics", {
            method: "PUT",
            headers: {Authorization: "Bearer invalid"},
            body: JSON.stringify({paintId: "paint-1", badgeId: null}),
        }),
        {DB: db},
    );

    assert.equal(response.status, 401);
    assert.equal(db.calls.length, 0);
});
