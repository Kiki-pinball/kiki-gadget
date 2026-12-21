VPX TABLE AUTHORING

Gadget owns this workflow and its reusable construction tools. The VPX plugin
owns the Kiki controller API; Visual Pinball owns editor and physics behavior;
Kiki owns machine profiles and runtime behavior. Detailed references are in
docs/vpx/README.md. Plugin API: https://github.com/Kiki-pinball/kiki-vpx-plugin/blob/main/docs/table-script.md

START WITH EVIDENCE

Record which guidance you used: the shared publication edition and topic revision,
or the repository commit plus local changes. A repository checkout and a downloaded
edition may differ. Read the selected topic's Guidance, Code and dependency note
together; a Code tab is not necessarily an installable subsystem. Humans and AI
must resolve missing dependencies before calling an example integrated. Follow the
target plugin version's contract when an older reference disagrees with it.

For a new or existing table with an already supported machine profile, start
with docs/vpx/connect-kiki.md (Table Guidance: Connect a table to Kiki). Its
Code tab uses tools/vpx/examples/kiki-bootstrap.vbs. Humans and AI use these
same sources. Replace the exact profile and physical-state hook, merge existing
handlers, and verify objects before treating the bootstrap as a working table.

Preserve the source table and its companion files. Prepare one versioned sibling
and revise that same version through review. Every playable or test VPX belongs
in the actual table directory, beside kiki/ and its relative resources. Only
extractions, reports and working scripts belong in subfolders. Record the exact
VPX path, table hash, profile ID, image version and loaded VPX/plugin/runtime
binary paths and hashes. Verify current applicable source and actual binaries;
a current checkout does not prove a current installation.

Use factory-manual reference IDs for switches, drivers and lights. Node addresses
are evidence, not table-facing IDs. Corroborate numbered objects with the manual,
profile, position, labels and observed behavior. Keep a compact ledger of
confirmed, inferred, candidate and unresolved mappings. Record every input and
output, including aliases, missing hardware and RGB channels versus actual
inserts. A nearby object or convincing name is not proof. Implement authorized
candidate mappings with their assumptions rather than repeatedly seeking approval.

PHYSICAL BALLS AND MECHANISMS

Prefer Ball objects placed and saved in the current VPX editor, including captive
balls. Verify that extraction and assembly preserve them. Keep those same balls
through serves, drains, saves, locks, VUKs, multiball and controller restarts.
Report actual sensor occupancy after startup settling and restart. Scripted cold
startup seeding is a documented compatibility fallback only, never an extra seed
beside saved balls. Do not create replacement balls, repair counts, synthesize
occupancy or teleport balls during play. Inspect virtual-helper internals.

For trough work, start with Gadget's complete physical trough
component in tools/vpx/templates/physical-trough and its placement guide in
docs/vpx/physical-trough-reference.md. Neither donor VPX is required. Preserve
its saved balls, floor, guides, cups, physical jam sensor and 100 ms same-ball
vacancy progression as one mechanism. Map destination manual IDs and translate
the complete component. Rotation, scaling, storage-count changes and a deep
installation require a separately designed and tested variant. The front cup
serves its actual ball only on the firmware coil; jam reflects real passage.
Ball radius and cup capture radius can differ: inspect the actual capture path.

Inspect the table's actual visible geometry before adding collision helpers.
Check native ramps, mesh transforms, heights, Collidable, Primitive Toy flags
and script overrides. A toy primitive supplies no physics even when Collidable
is enabled. Repair the suitable existing collider and avoid duplicate shells.
Visible travel must follow the actual wireform or guide; do not force it with
unrelated invisible deflectors. Hidden physical subways are appropriate below
the playfield and may differ from the real machine while preserving the ball.

Cover an entrance hole's full aperture and ball-radius margin with catchment.
Use cup Hit/UnHit and native occupancy for a held-ball switch: capture can stop
the ball before it reaches a nested Trigger. Check launch energy, an open exit
mouth and the whole swept ball volume independently. A ball center must clear a
return surface by at least its radius. More kick power cannot fix an obstructed
exit. Hidden containment must leave skill shots and other nearby entries open
at their own heights. Coil commands and elapsed time do not prove arrival.

SCRIPT, DISPLAY AND EDITOR PRACTICE

Use the current plugin controller guide and explicitly selected loader reference.
Preserve working physics, animation and mechanical audio plus their dependencies.
For nFozzy/Fleep integration, use docs/vpx/vpw-physics-and-sound.md and its
code adapters: ROM-owned flipper motion, one timer/contact/audio owner, correct
collection delivery and separate ball enumeration indices from persistent IDs.
The ROM replaces original scripted score displays, music, callouts and rules;
hide the old display's saved objects too. Preserve decorative art. Give each
destructive output queue one reader, keep its level range and data shape, and
cache RGB values in script before writing light properties. Check actual object
enablement, hit height, hit-event flags and collection delivery: the old start
routine may have enabled sensors that the replacement script must now enable.

Never alter VLM_Lightmaps or VLM_Visuals, including objects, layer slots,
visibility and lock flags. Apply docs/vpx/table-layers.md to other objects; keep
uncertain associations in sort_me. Move non-protected Timer editor centers to a
compact grid just outside the bottom-left table limits on main. Organization
changes layers and those centers only; it must not change gameplay properties.

VERIFY AND HAND OFF

Use the read-only audit, inventory, mapping ledger and script checks; verify
the assembled VPX and embedded/sidecar script equality. Select vpxtool explicitly
when PATH is ambiguous. Commands run from the Gadget repository root under
tools/vpx. Runtime-source inventory requires --kiki-src or KIKI_SOURCE_DIR;
there is no inferred sibling source. --loader selects a current plugin helper
for helper checks. Gadget's build needs neither source checkout.

The user owns VPX gameplay testing by default. Deliver a normal playable sibling
with no injected coin/start/plunger actions and no timed exit or QuitPlayer
automation. Specifically requested or very tedious automated checks need a
separate disclosed harness, retired afterward. Static checks and builds continue
normally. A closed window is not proof that the user pressed Escape; report
known harness/tool stops and leave unknown causes unknown.

Ask for real-time cold start, coin/start, same-ball serve through jam and shooter,
launch, scoring, natural drain and next serve; include affected locks, multiball,
empty-coil firing, restart and nearby shots. Inspect ball identities, positions
and count: a constant count can include balls falling below the table. Separate
static verification, startup, service tests, user-confirmed gameplay and physical
calibration. Fast attract capture is geometry evidence, not ROM timing or normal
performance evidence. Compare real-time script, physics and rendering cost before
assigning a slowdown to the script. Preserve concrete findings and the next
needed test beside the table; general lessons belong in Gadget's references.

Use one compact result record per changed subsystem: inputs and versions; objects
and assets required; input/output owner; edits made; checks run with evidence;
unrun checks or failures; and the next concrete action. Mark results as static,
observed in service mode, observed in gameplay, or pending. Keep mapping confidence
separate from verification: a plausible ID and a passing parser prove different
things. A limitation needs a named missing object, asset, API or measurement,
not a general claim that the table is "mostly working."
