// SPDX-License-Identifier: GPL-3.0-or-later
// BFV 1.2 engine branch 0x6f972c and pilot control 0x696260..0x696721.
// The force and input equations come from the recovered DC Neo rotor callback.
// All positions, axes, controls and blade coefficients come from this import.
(() => {
    const profiles = __BFV_AIRFRAMES__;
    const projectiles = __BFV_PROJECTILES__;
    const radians = Math.PI / 180;
    const dot = (a,b) => a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    const scale = (v,k) => [k*v[0],k*v[1],k*v[2]];
    const sub = (a,b) => [a[0]-b[0],a[1]-b[1],a[2]-b[2]];
    const clamp = (v,min,max) => Math.min(max,Math.max(min,v));
    const toward = (start,target,amount) => start+clamp(target-start,-amount,amount);
    const torqueKnots = [[0,.7],[.1,.8],[.3,.9],[.6,1],[.85,.85],[1,.7]];
    const torqueFraction = rpm => {
        const x=Math.min(1,Math.abs(rpm));
        for(let i=1;i<torqueKnots.length;++i){
            const [a,ya]=torqueKnots[i-1], [b,yb]=torqueKnots[i];
            if(x<=b)return ya+(yb-ya)*(x-a)/(b-a);
        }
        return .7;
    };

    function rotorFrame(e, rotors) {
        const commands = [], state = {op: 'propellerState'};
        const dt = e.seconds, up = [e.upX, e.upY, e.upZ];
        const velocity = [e.velX,e.velY,e.velZ], spin = [e.spinX,e.spinY,e.spinZ];
        const drift = sub(velocity,scale(up,e.verticalSpeed));
        const apply = (point,force) => commands.push({op:'forceAtPoint',
            x:point[0],y:point[1],z:point[2],fx:force[0],fy:force[1],fz:force[2]});
        for (const [i, r] of rotors.entries()) {
            const p=r.point, axis=r.axis;
            let angle=e['angle'+i]||0, rate=e['rate'+i]||0, rpm=e['rpm'+i]||0, incidence=e['incidence'+i]||0;
            if(e.running){
                const zero = r.decrease && e.throttle<.07 && Math.abs(e.verticalSpeed)<.25;
                const target = zero ? 0 : (r.neutral+(r.collective-r.neutral)*clamp(e[r.input],-1,1))*radians;
                const slew = zero ? 10 : r.slew;
                incidence = slew>0 ? toward(incidence,target,slew*dt*radians) : target;
            }
            if(!r.reset){
                rate=toward(rate,(e.running?1:0)*r.rate,Math.abs(r.acceleration)*dt);
                angle=clamp(angle+rate*dt,-r.limit,r.limit);
            }else angle=toward(angle,Math.sign(r.acceleration)*(e.running?r.limit:0),dt*Math.abs(r.acceleration));
            rpm=e.running?clamp(rpm+.05*(angle/r.limit-(e['feedback'+i]||0)-.5*rpm),-1.25,1.25):0;
            const height=e.height+dot(up,p);
            let feedback=0, airflow=0, unloadedForce=0;
            if(height<e.water)rpm=0;
            else{
                const arm=[spin[1]*p[2]-spin[2]*p[1],spin[2]*p[0]-spin[0]*p[2],spin[0]*p[1]-spin[1]*p[0]];
                airflow=dot(axis,arm)+dot(axis,velocity)*r.airflow;
                const drive=(3.5*r.differential/.94)*(rpm*Math.abs(rpm)+.1*Math.abs(rpm));
                const torque=r.torque*torqueFraction(rpm);
                feedback=clamp(.99*(torque!==0?drive/torque:drive),-1.25,1.25);
                const density=(1-clamp(height/1000,0,1))*clamp((r.ceiling-height)/100,0,1);
                let force=(incidence*drive-airflow*(1+Math.abs(incidence))/r.slip)*density;
                unloadedForce=force;
                if(rpm<1.1920928955078125e-7){
                    force*=.05;
                    if(Math.abs(e.velY)>3)force+=e.velY*r.windmill;
                }
                if(!r.lift){
                    const half=scale(axis,force*.5);apply(p,half);apply(scale(p,-1),scale(half,-1));
                }else{
                    const vertical=scale(up,dot(axis,up));let horizontal=sub(axis,vertical);
                    if(dot(drift,drift)<36){
                        apply(p,scale(drift,-.6));
                        const tilt=Math.acos(clamp(e.upY,0,1)), damp=r.damping*radians;
                        if(tilt<damp)horizontal=scale(horizontal,Math.sin(tilt/damp*Math.PI*.5));
                    }
                    apply(p,vertical.map((v,k)=>(v+horizontal[k])*force));
                    if(rpm>1.1920928955078125e-7&&r.horizontal>1)
                        apply([0,0,0],scale(horizontal,(r.horizontal-1)*force));
                }
            }
            state['angle'+i]=angle;state['rate'+i]=rate;state['rpm'+i]=rpm;
            state['incidence'+i]=incidence;state['feedback'+i]=feedback;
            let degrees=Math.fround(rpm)*(Math.abs(Math.fround(rpm))<Math.fround(.08)?400:20);
            if(degrees<1.1920928955078125e-7&&Math.abs(airflow)>1.5)degrees=unloadedForce;
            state['bladeDegrees'+i]=Math.fround(Math.fround(degrees)*10);
        }
        commands.push(state);return commands;
    }
    return {
    projectileSpawn(event) {
        const profile = projectiles[event.projectile];
        return profile ? [{op: 'followRunningEngine', ground: profile.ground, air: profile.air}] : [];
    },
    vehicleForces(event) {
        const frame=profiles[event.root.toLowerCase()];
        if(!frame)return [];
        if(event.phase==='selectPropellers'){
            const commands=[{op:'replacePropellers'}];
            if(event.canBindPropellerVisual)for(const [i,r] of frame.rotors.entries()){
                if(r.visual)commands.push({op:'bindPropellerVisual',engine:r.name,rpm:'rpm'+i,degrees:'bladeDegrees'+i});
            }
            return commands;
        }
        if(event.phase==='propellers')return rotorFrame(event,frame.rotors);
        if(!event.pilot || !(event.seconds>0))return [];
        const profile=frame.control;
        const clamp = x => Math.max(-1, Math.min(1, x));
        const choose = (input, correction) => ((correction < input && input <= 0) ||
                                              (correction > input && input >= 0)) ? correction : input;
        const angular = (axis, index, spin) => {
            const rate = event[spin];
            const assist = clamp((rate + rate / event.seconds * profile[index + 1]) * profile[index]);
            return choose(event[axis], assist);
        };
        const full = Math.cos(profile[8] * Math.PI / 180);
        const cutoff = Math.cos(profile[9] * Math.PI / 180);
        let lift = 0;
        if (event.upY > cutoff) {
            const acceleration = event.verticalAcceleration - event.gravity * event.gravityModifier;
            lift = clamp((event.verticalSpeed + acceleration * profile[7]) * profile[6]);
            if (event.upY < full) lift *= (event.upY - cutoff) / (full - cutoff);
        }
        return [{op: 'aircraftInput', pitch: angular('pitch', 0, 'spinRight'),
                 yaw: angular('yaw', 2, 'spinUp'), roll: angular('roll', 4, 'spinForward'),
                 throttle: choose(event.throttle, lift)}];
    }
    };
})()
