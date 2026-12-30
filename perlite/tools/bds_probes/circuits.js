import {world, system, BlockPermutation} from '@minecraft/server';

// Isolated lanes driven by the same 12-tick pulse, after a settling interval.
const samples = [];
const train = [];
const edges = [36, 37, 42, 44, 48, 52, 54, 56, 62, 69];
let origin;
const timer = system.runInterval(() => {
    const dim = world.getDimension('overworld');
    const block = (x,z,y=80) => dim.getBlock({x,y,z});
    if (!block(5,5)) return;
    const set = (x,z,name,states={},y=80) =>
        block(x,z,y).setPermutation(BlockPermutation.resolve('minecraft:'+name, states));
    if (origin === undefined) {
        origin = system.currentTick;
        for (let lane=0; lane<6; ++lane) {
            const z=lane*3;
            set(4,z,'air');
            set(5,z,'stone',{},79);
            if (lane<4)
                set(5,z,'unpowered_repeater',{'minecraft:cardinal_direction':'west',repeater_delay:lane});
            else if (lane===4) set(5,z,'redstone_lamp');
            else set(5,z,'redstone_wire');
        }
        return;
    }
    const t=system.currentTick-origin-20;
    if (t===0 || t===12 || edges.includes(t))
        for(let lane=0;lane<6;++lane) set(4,lane*3,(t===0 || edges.indexOf(t)%2===0)?'redstone_block':'air');
    if ((t>0 && t<=24) || (t>36 && t<=84)) {
        (t<=24 ? samples : train).push(Array.from({length:6},(_,lane)=>{
            const b=block(5,lane*3);
            return lane===5 ? b.permutation.getState('redstone_signal') :
                Number(b.typeId==='minecraft:powered_repeater'||b.typeId==='minecraft:lit_redstone_lamp');
        }));
    }
    if (t===84) {
        console.warn('AUTO_CIRCUIT_TRAIN '+JSON.stringify(train));
        console.warn('AUTO_CIRCUIT_PULSE '+JSON.stringify(samples));
        console.warn('AUTOMATION_DONE');
        system.clearRun(timer);
    }
},1);
