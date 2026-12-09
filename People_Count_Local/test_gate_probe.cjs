const test = require('node:test');
const assert = require('node:assert/strict');
const {GateProbe} = require('./web/app.js');

function scene(seq, columns=[], depth=500) {
  const frame={boot_id:'test',seq,distance_mm:Array(64).fill(2400),target_status:Array(64).fill(5),nb_target_detected:Array(64).fill(1)};
  for(let r=0;r<8;r++)for(const c of columns)frame.distance_mm[r*8+c]=depth;
  return {quality:'good',background_zones:64,background_mm:Array(64).fill(2400),background_valid:Array(64).fill(true),frame};
}

test('empty data is clear; a crossing can activate A then B independently',()=>{
  const p=new GateProbe();
  assert.deepEqual(p.update(scene(1),0).halves.map(h=>h.on),[false,false]);
  assert.deepEqual(p.update(scene(2,[1]),200).halves.map(h=>h.on),[true,false]);
  assert.deepEqual(p.update(scene(3,[1,6]),400).halves.map(h=>h.on),[true,true]);
  p.update(scene(4,[6]),600);
  assert.deepEqual(p.update(scene(5,[6]),800).halves.map(h=>h.on),[false,true]);
  p.update(scene(6),1000);
  assert.deepEqual(p.update(scene(7),1200).halves.map(h=>h.on),[false,false]);
});

test('far objects are excluded from the simulated 0.8m passage',()=>{
  const result=new GateProbe().update(scene(1,[1,6],1600),0);
  assert.deepEqual(result.halves.map(h=>h.cells),[0,0]);
  assert.equal(result.mask.some(Boolean),false);
});

test('an occluder too close to the sensor is unknown rather than clear',()=>{
  const result=new GateProbe().update(scene(1,[1,6],60),0);
  assert.deepEqual(result.halves.map(h=>h.on),[null,null]);
  assert.match(result.message,/quá sát/);
});

test('missing measurements produce unknown rather than clear',()=>{
  const p=new GateProbe();p.update(scene(1,[1]),0);
  const data=scene(2);
  for(let r=0;r<8;r++)for(let c=0;c<4;c++)data.frame.nb_target_detected[r*8+c]=0;
  const result=p.update(data,200);
  assert.deepEqual(result.halves[0],{known:false,cells:null,on:null});
  assert.equal(result.halves[1].known,true);
});

test('duplicate packets do not create new samples or convert missing data into clear',()=>{
  const p=new GateProbe(),data=scene(1,[1]);p.update(data,0);
  assert.equal(p.update(data,600).halves[0].on,true);
  assert.equal(p.update(data,900).available,false);
  assert.equal(p.update(data,1000).available,false);
  assert.equal(p.update(scene(2),1100).halves[0].on,false);
});

test('baseline holes are not treated as measured empty areas',()=>{
  const data=scene(1,[1]);
  for(let r=0;r<8;r++)for(let c=0;c<3;c++)data.background_valid[r*8+c]=false;
  data.background_zones=40;
  const result=new GateProbe().update(data,0);
  assert.equal(result.halves[0].known,false);
  assert.equal(result.halves[1].known,true);
});

test('axis selection changes which half contains a target',()=>{
  const p=new GateProbe('row'),data=scene(1,[1]);
  assert.deepEqual(p.update(data,0).halves.map(h=>h.cells),[4,4]);
  p.setAxis('col');
  assert.deepEqual(p.update(data,200).halves.map(h=>h.cells),[8,0]);
});

test('stale or uncalibrated input clears the diagnostic confidence',()=>{
  const p=new GateProbe();p.update(scene(1,[1]),0);
  assert.equal(p.update({...scene(2),quality:'stale'},200).available,false);
  assert.equal(p.update({...scene(3),quality:'uncalibrated'},400).halves[0].on,null);
});
