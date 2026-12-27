const assert = require('node:assert/strict');
const fs = require('node:fs');
const { execFileSync } = require('node:child_process');
const Ajv = require('../web/node_modules/ajv');
const validate = new Ajv({ strict: false, allErrors: true }).compile(require('../schema/profile.json'));

function check(profile, label) {
    assert(validate(profile), `${label}: ${JSON.stringify(validate.errors)}`);
    const saved = JSON.parse(execFileSync('.pio/profile-test/roundtrip', { input: JSON.stringify(profile) }));
    assert(validate(saved), `${label} saved: ${JSON.stringify(validate.errors)}`);
    assert.deepEqual(saved.phases.map(p => p.transition.target), profile.phases.map(p => p.transition?.target ?? 'time'));
}

const files = fs.readdirSync('data/p').filter(f => f.endsWith('.json'));
assert(files.length >= 6);
for (const file of files) check(require(`../data/p/${file}`), file);
const fixture = structuredClone(require('../data/p/adapt.json'));
assert(!validate({ ...fixture, dose: 0.5 }));
for (const target of ['time', 'volumetric', 'pumped', 'invalid']) {
    fixture.phases[0].transition.target = target;
    if (target === 'invalid') assert(!validate(fixture));
    else check(fixture, target);
}
console.log(`Validated ${files.length} profiles and firmware round-trips`);
