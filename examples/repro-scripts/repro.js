// @ts-check
// "Since the coupon feature went in, customers say 'Place order' sometimes does
// nothing. Clicking does nothing, but Ctrl+Return works." (ticket 412)
//
// Run in a project whose application is this order form (design 0035):
//
//   sonde run repro.js                       0: the order was placed; 4: it wasn't
//   git bisect run sonde run --bisect repro.js
//
// sonde.d.ts, next to it, is what an editor completes it from (`sonde types`).

// Build and start the application, and wait until Sonde listens. It is stopped when
// the script ends, whatever happens.
start();

// The steps from the ticket. A step that can't be done (an object that isn't there)
// throws, and the script ends with exit status 1: it couldn't test, rather than "bad".
input_text({ object: "#couponEdit", text: "SAVE10" });
input_click({ object: "#applyCoupon" });
input_click({ object: "#placeOrder" });

// The check. The application logs each order it places; sinceSequence 0 looks at
// everything since it started, not only what comes after this line.
check(event_wait({ contains: "Order placed", sinceSequence: 0, timeoutMs: 2000 }),
      "clicking Place order places the order");
