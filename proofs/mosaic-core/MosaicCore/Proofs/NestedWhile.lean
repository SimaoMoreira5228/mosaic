import MosaicCore.Proofs.TryFunc
import MosaicCore.Proofs.WhileRun

namespace MosaicCore

def RunGood (sigs : List Sig) (fuel : Nat) (c : Config) : Prop :=
  match run sigs fuel c with
  | .stuck _ => False
  | .outOfFuel _ => True
  | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl

theorem RunGood.unfold {sigs : List Sig} {fuel : Nat} {c : Config} :
    RunGood sigs fuel c =
      match run sigs fuel c with
      | .stuck _ => False
      | .outOfFuel _ => True
      | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := rfl

theorem good_of_reaches_terminal (sigs : List Sig) {c cFin : Config} {fl : Cnt}
    (hr : Reaches sigs c (cFin.withKs [])) (hI : Inv [] cFin fl) (hOwn : ResOwn cFin fl) :
    ∀ fuel, RunGood sigs fuel c := by
  intro fuel
  have hnot := Reaches.run_not_stuck hr rfl fuel
  rw [RunGood]
  cases h : run sigs fuel c with
  | stuck d =>
    rw [h] at hnot
    exact hnot
  | outOfFuel d => trivial
  | finished d =>
    rw [h] at hnot
    subst hnot
    have hOwn' : ResOwn (cFin.withKs []) fl := by
      obtain ⟨v, t, hv, ho⟩ := hOwn
      exact ⟨v, t, hv, ho⟩
    exact ⟨fl, Inv.withKs hI [], hOwn'⟩

theorem RunGood.of_reaches {sigs : List Sig} {c c' : Config}
    (hr : Reaches sigs c c') (h : ∀ fuel, RunGood sigs fuel c') :
    ∀ fuel, RunGood sigs fuel c := by
  intro fuel
  have hq : ∀ f, f ≤ fuel → match run sigs f c' with
      | .stuck _ => False
      | .outOfFuel _ => True
      | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
    intro f _
    have hf := h f
    rw [RunGood] at hf
    exact hf
  rw [RunGood]
  exact run_of_reaches_prop_bounded sigs
    (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl) hr fuel hq fuel (Nat.le_refl fuel)

inductive LoopFrag (sigs : List Sig) : Nat → AState → List Var → Stmt → Prop where
  | plain {d : Nat} {σ : AState} {live : List Var} {s : Stmt}
      (htry : s.tryOK sigs = true) (hcheck : checkStmt sigs σ live s = .ok σ) :
      LoopFrag sigs d σ live s
  | loop {d : Nat} {σ : AState} {live : List Var} {tx : Var} {body : Stmt}
      (hcheck : checkStmt sigs σ live (.whileLoop (.var tx) body) = .ok σ)
      (hbody : LoopFrag sigs d σ (body.vars ++ live) body) :
      LoopFrag sigs (d + 1) σ live (.whileLoop (.var tx) body)

inductive LoopShape (sigs : List Sig) : Stmt → Prop where
  | plain {s : Stmt} (htry : s.tryOK sigs = true) : LoopShape sigs s
  | loop {tx : Var} {body : Stmt} (hbody : LoopShape sigs body) :
      LoopShape sigs (.whileLoop (.var tx) body)

theorem loopFrag_of_shape (sigs : List Sig) :
    ∀ {s : Stmt}, LoopShape sigs s →
      ∀ {σ : AState} {live : List Var},
        checkStmt sigs σ live s = .ok σ →
        ∃ d, LoopFrag sigs d σ live s
  | _, .plain htry, _, _, hcheck => ⟨0, LoopFrag.plain htry hcheck⟩
  | .whileLoop (.var tx) body, .loop hbodyShape, σ, live, hcheck => by
    obtain ⟨_, info, σb, hinfo, havail, hty, _, hcb, hdec⟩ := whileLoop_inv hcheck
    have hσb : σb = σ := of_decide_eq_true hdec
    have hcb' : checkStmt sigs σ (body.vars ++ live) body = .ok σ := by
      simpa [hσb] using hcb
    obtain ⟨d, hbody⟩ := loopFrag_of_shape sigs hbodyShape (σ := σ) (live := body.vars ++ live) hcb'
    exact ⟨d + 1, LoopFrag.loop hcheck hbody⟩

theorem loopfrag_try_good (sigs : List Sig) {d : Nat} {σ : AState} {live : List Var}
    {s : Stmt} (htry : s.tryOK sigs = true) (hcheck : checkStmt sigs σ live s = .ok σ) :
    ∀ (c : Config) (rest : List Task) (K : Nat) (env0 : List (Var × Addr)),
      Inv σ c 0 → c.result = none → c.defers = [] → c.env = env0 →
      (∀ (cZ : Config) (f : Nat), f ≤ K → Inv σ cZ 0 → cZ.result = none →
        cZ.defers = [] → cZ.env = env0 → cZ.ks = rest → RunGood sigs f cZ) →
      ∀ fuel, fuel ≤ K → RunGood sigs fuel (c.withKs (Task.run s :: rest)) := by
  intro c rest K env0 hI hres hdef hEnv hOracle fuel hle
  have hresNil : (c.result.map Val.refs).getD [] = [] := by rw [hres]; rfl
  have hDefNil : DefersInv σ c.defers := by rw [hdef]; exact DefersInv.nil σ
  have hRun := run_try sigs s σ live σ hcheck htry
  rcases hRun c rest hI hresNil hres hDefNil with
    ⟨c1, hr1, hI1, he1, hnone1, hdef1, _⟩ |
    ⟨cR, hrR, hIR, _, hdefR, hksR, v, t, hvR, hOwnR⟩
  · have hQ : ∀ f, f ≤ fuel → RunGood sigs f (c1.withKs rest) := by
      intro f hf
      have hfK : f ≤ K := Nat.le_trans hf hle
      have hres1 : (c1.withKs rest).result = none := by simpa using hnone1
      have hdef1' : (c1.withKs rest).defers = [] := by
        rw [show (c1.withKs rest).defers = c1.defers from rfl, hdef1, hdef]
      have henv1 : (c1.withKs rest).env = env0 := by
        rw [show (c1.withKs rest).env = c1.env from rfl, he1]
        exact hEnv
      exact hOracle (c1.withKs rest) f hfK (Inv.withKs hI1 rest) hres1 hdef1' henv1 rfl
    have hb := run_of_reaches_prop_bounded sigs
      (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl) hr1 fuel hQ fuel (Nat.le_refl fuel)
    rw [RunGood]
    exact hb
  · have hTerm : ∀ f, f ≤ fuel → match run sigs f cR with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
      intro f _
      cases f with
      | zero => simp [run]
      | succ m =>
        have hrunR : run sigs (m + 1) cR = .finished cR := by
          simp [run, hksR]
        rw [hrunR]
        exact ⟨0, hIR, v, t, hvR, hOwnR⟩
    have hb := run_of_reaches_prop_bounded sigs
      (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl) hrR fuel hTerm fuel (Nat.le_refl fuel)
    rw [RunGood]
    exact hb

theorem while_step_data (sigs : List Sig) {σ : AState} {live : List Var}
    {tx : Var} {body : Stmt}
    (hcheck : checkStmt sigs σ live (.whileLoop (.var tx) body) = .ok σ) :
    ∃ (info : PInfo) (i : VarInfo),
      analyze σ (.var tx) = .ok info ∧ σ.lookup tx = some i ∧
      i.init = Init.avail ∧ i.ty = Ty.int ∧
      checkStmt sigs σ (body.vars ++ live) body = .ok σ := by
  obtain ⟨_, info, σb, hinfo, havailRoot, hty, _, hcb, hdec⟩ := whileLoop_inv hcheck
  have hσb : σb = σ := of_decide_eq_true hdec
  have hcb' : checkStmt sigs σ (body.vars ++ live) body = .ok σ := by
    simpa [hσb] using hcb
  have hShape : ∃ (j : VarInfo) (hlookup : σ.lookup tx = some j),
      info = ⟨j.ty, [⟨Root.frame tx, []⟩], true, true, tx⟩ := by
    cases hlk : σ.lookup tx with
    | none =>
      unfold analyze at hinfo
      rw [hlk] at hinfo
      simp at hinfo
    | some j =>
      have hav := analyze_var_ok hlk
      rw [hav] at hinfo
      refine ⟨j, rfl, ?_⟩
      simpa using hinfo.symm
  obtain ⟨j, hj, hshape⟩ := hShape
  obtain ⟨i, hiRoot, hinit⟩ := havailRoot
  have hroot : info.root = tx := by rw [hshape]
  have hi : σ.lookup tx = some i := by
    rw [hroot] at hiRoot
    exact hiRoot
  have hij : i = j := by
    rw [hi] at hj
    exact Option.some.inj hj
  have hity : i.ty = Ty.int := by
    rw [hij]
    rw [hshape] at hty
    exact hty
  exact ⟨info, i, hinfo, hi, hinit, hity, hcb'⟩

theorem loopfrag_run_good (sigs : List Sig) :
    ∀ (d : Nat) (σ : AState) (live : List Var) (s : Stmt),
      LoopFrag sigs d σ live s →
      ∀ (c : Config) (rest : List Task) (K : Nat) (env0 : List (Var × Addr)),
        Inv σ c 0 → c.result = none → c.defers = [] → c.env = env0 →
        (∀ (cZ : Config) (f : Nat), f ≤ K → Inv σ cZ 0 → cZ.result = none →
          cZ.defers = [] → cZ.env = env0 → cZ.ks = rest → RunGood sigs f cZ) →
        ∀ fuel, fuel ≤ K → RunGood sigs fuel (c.withKs (Task.run s :: rest)) := by
  intro d
  induction d with
  | zero =>
    intro σ live s hfrag c rest K env0 hI hres hdef hEnv hOracle fuel hle
    cases hfrag with
    | plain htry hcheck =>
      exact loopfrag_try_good (d := 0) sigs htry hcheck c rest K env0 hI hres hdef hEnv hOracle fuel hle
  | succ d ih =>
    intro σ live s hfrag c rest K env0 hI hres hdef hEnv hOracle fuel hleK
    cases hfrag with
    | plain htry hcheck =>
      exact loopfrag_try_good (d := d + 1) sigs htry hcheck c rest K env0 hI hres hdef hEnv hOracle fuel hleK
    | @loop _ _ _ tx body hcheck hbody =>
      obtain ⟨info, i, hinfo, hlook, hinit, hty, _⟩ := while_step_data sigs hcheck
      let wst : Stmt := Stmt.whileLoop (.var tx) body
      have main : ∀ n, n ≤ K → ∀ (c0 : Config),
          Inv σ c0 0 → c0.result = none → c0.defers = [] → c0.env = env0 →
          RunGood sigs n (c0.withKs (Task.run wst :: rest)) := by
        intro n
        induction n using Nat.strongRecOn with
        | ind n ihn =>
          intro hnK c0 hI0' hres0 hdef0 hEnv0
          cases n with
          | zero =>
            rw [RunGood]
            simp [run]
          | succ m =>
            let cs := c0.withKs (Task.run wst :: rest)
            let cNs : Config := { c0 with ks := Task.run body :: Task.run wst :: rest }
            let cZs : Config := { c0 with ks := rest }
            have hne : cs.ks ≠ [] := by simp [cs]
            have hIcs : Inv σ cs 0 := Inv.withKs hI0' (Task.run wst :: rest)
            have hRcs : NoRefs (c0.withKs rest) :=
              (Inv.noRefs (Inv.withParts hI0' rfl rfl rfl) (by rw [hres0]; rfl)).withKs rest
            obtain ⟨envC', hE', hN', _⟩ := hIcs
            obtain ⟨a', nv', ctx', ha', hv', _, _⟩ := hE'.split hN' hlook
            obtain ⟨w', hw', hown'⟩ := hv'.avail hinit
            rw [hty] at hown'
            obtain ⟨k', hk'⟩ := Owns.int_value hown'
            rw [hk'] at hw'
            have hresolve' : resolve (c0.withKs rest) [] (.var tx) = some (⟨a', []⟩, false) := by
              simp [resolve]
              simpa [cs, Config.withKs] using ha'
            have hacc' : accessRef (c0.withKs rest) [] [] Mode.shared (.var tx) =
                some ⟨a', []⟩ :=
              accessRef_ok hRcs hresolve' [] Mode.shared
            have hstep' : step sigs cs = some (if k' != 0 then cNs else cZs) := by
              have hstepDef' : step sigs cs =
                  (accessRef (c0.withKs rest) [] [] Mode.shared (.var tx)).bind fun r =>
                    (c0.mem.read r).bind fun v =>
                      match v with
                      | .int n => if n = 0 then some cZs else some cNs
                      | _ => none := by
                simp [cs, wst, cNs, cZs, step, stepStmt, Config.withKs]
                rfl
              rw [hstepDef', hacc']
              simp only [Option.bind_some]
              rw [show c0.mem.read ⟨a', []⟩ = some (Val.int k') from Mem.read_root hw']
              by_cases hk0 : k' = 0
              · simp [hk0]
              · simp [hk0]
            have hrun' : run sigs (m + 1) cs =
                run sigs m (if k' != 0 then cNs else cZs) := by
              cases hkl : cs.ks with
              | nil => exact absurd hkl hne
              | cons t ts => simp only [run, hkl, hstep']
            change RunGood sigs (m + 1) cs
            rw [RunGood, hrun']
            by_cases hk0 : (k' != 0) = true
            · rw [if_pos hk0]
              have hBodyOracle : ∀ (cZb : Config) (f : Nat), f ≤ m →
                  Inv σ cZb 0 → cZb.result = none → cZb.defers = [] →
                  cZb.env = env0 → cZb.ks = Task.run wst :: rest → RunGood sigs f cZb := by
                intro cZb f hf hIZ hresZ hdefZ hEnvZ hksZ
                have hlt : f < m + 1 := Nat.lt_succ_of_le hf
                have hfK : f ≤ K := Nat.le_trans hf (Nat.le_of_succ_le hnK)
                have hGood := ihn f hlt hfK cZb hIZ hresZ hdefZ hEnvZ
                have hwith : cZb.withKs (Task.run wst :: rest) = cZb := by
                  rw [← hksZ]
                  rfl
                rw [hwith] at hGood
                exact hGood
              exact ih σ (body.vars ++ live) body hbody c0 (Task.run wst :: rest) m env0
                hI0' hres0 hdef0 hEnv0 hBodyOracle m (Nat.le_refl m)
            · have hkzero : (k' != 0) = false := by
                cases h : (k' != 0) <;> simp_all
              rw [if_neg hk0]
              have hfK : m ≤ K := Nat.le_of_succ_le hnK
              have hIZ : Inv σ cZs 0 := Inv.withParts hI0' rfl rfl rfl
              exact hOracle cZs m hfK hIZ hres0 hdef0 hEnv0 rfl
      exact main fuel hleK c hI hres hdef hEnv

def NestedWhileFunc (sigs : List Sig) (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧
  (∀ p ∈ f.locals, p.2.fragOK sigs = true) ∧
  (∃ tx body, f.body = Stmt.whileLoop (.var tx) body ∧ LoopShape sigs body) ∧
  f.result.fragOK sigs = true

theorem WhileFunc.toNested {sigs : List Sig} {f : Func} (hw : WhileFunc sigs f) :
    NestedWhileFunc sigs f := by
  obtain ⟨hpar, hloc, ⟨tx, body, hbody, htry⟩, hres⟩ := hw
  exact ⟨hpar, hloc, ⟨tx, body, hbody, LoopShape.plain htry⟩, hres⟩

theorem nested_while_core (sigs : List Sig) (f : Func) (hw : NestedWhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ cLoop : Config, Reaches sigs f.start.config cLoop ∧
      ∀ fuel, RunGood sigs fuel cLoop := by
  obtain ⟨hpar, hlocFrag, ⟨tx, body, hbodyEq, hshape⟩, hresFrag⟩ := hw
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, _, σfin, hex, _⟩ := hc
  rw [hbodyEq] at h2
  obtain ⟨hσ2, info, σb, hinfo, havailRoot, hty, _, hcb, hdec⟩ := whileLoop_inv h2
  subst σ2
  have hσb : σb = σ1 := of_decide_eq_true hdec
  have hcb' : checkStmt sigs σ1 (body.vars ++ f.result.vars) body = .ok σ1 := by
    simpa [hσb] using hcb
  obtain ⟨d, hbodyFrag⟩ :=
    loopFrag_of_shape sigs hshape (σ := σ1) (live := body.vars ++ f.result.vars) hcb'
  have hfragOuter : LoopFrag sigs (d + 1) σ1 f.result.vars f.body := by
    rw [hbodyEq]
    exact LoopFrag.loop h2 hbodyFrag
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  obtain ⟨e0, hE0, hN0, hA0⟩ := start_params f.params hpar [] []
    ⟨fun _ => none, 0, []⟩ 0 σ0
    EnvOK.nil (by simp [NodupKeys]) (by simpa [Builder.cfg] using empty_acct) hpf
  rcases hstart : bindStartParams f.params ⟨fun _ => none, 0, []⟩ [] with ⟨b0, envBase⟩
  rw [hstart] at hE0 hA0
  simp only at hE0 hA0
  let cBase : Config := b0.cfg envBase
  have hIbase : Inv σ0 cBase 0 :=
    ⟨e0, hE0, hN0, hA0.congr (Cnt.ext fun y => by simp)⟩
  let inner : Stmt := Stmt.seq f.body (.ret f.result)
  have hto : f.toStmt = f.locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner := by
    simp [Func.toStmt, hbodyEq, inner]
  obtain ⟨c1, hreachLocals, hI1, hres1, hdef1⟩ :=
    bindLocals_reach sigs (f.body.vars ++ f.result.vars) f.locals σ0 σ1 inner cBase
      h1 (fun p hp => hlocFrag p hp) hIbase rfl rfl
  have hdef1' : c1.defers = [] := by
    simpa [cBase, Builder.cfg] using hdef1
  let restL : List Task :=
    Task.run (.ret f.result) :: c1.env.map fun p => Task.exitScope p.2
  let cLoop : Config := c1.withKs (Task.run f.body :: restL)
  have hCore : ∀ fuel, RunGood sigs fuel cLoop := by
    intro fuel
    have hOracle : ∀ (cZ : Config) (m : Nat), m ≤ fuel → Inv σ1 cZ 0 →
        cZ.result = none → cZ.defers = [] → cZ.env = c1.env →
        cZ.ks = restL → RunGood sigs m cZ := by
      intro cZ m _ hIZ hnoneZ hdefZ henvZ hksZ
      obtain ⟨cFin, flF, hreach, hInvFin, hOwnFin⟩ :=
        tail_reaches sigs f σ1 c1.env r σfin h3 hresFrag hex cZ hIZ henvZ hnoneZ
      have hwith : cZ.withKs restL = cZ := by
        rw [← hksZ]
        rfl
      have hreachZ : Reaches sigs cZ (cFin.withKs []) := by
        rw [← hwith]
        exact hreach
      exact good_of_reaches_terminal sigs hreachZ hInvFin hOwnFin m
    exact loopfrag_run_good sigs (d + 1) σ1 f.result.vars f.body hfragOuter
      c1 restL fuel c1.env hI1 hres1 hdef1' rfl hOracle fuel (Nat.le_refl fuel)
  have hseq : step sigs (c1.withKs
      (Task.run inner :: c1.env.map fun p => Task.exitScope p.2)) = some cLoop := by
    simp [inner, cLoop, restL, step, stepStmt, Config.withKs]
  have hc0 : f.start.config = cBase.withKs
      (Task.run f.toStmt :: envBase.map fun p => Task.exitScope p.2) := by
    simp [cBase, Func.start, hstart, Builder.cfg, Config.withKs]
  have hstartEq : f.start.config = cBase.withKs
      (Task.run (f.locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner) ::
        envBase.map fun p => Task.exitScope p.2) := by
    simpa [hto] using hc0
  have hreachStart : Reaches sigs f.start.config cLoop := by
    rw [hstartEq]
    exact Reaches.trans hreachLocals (Reaches.step hseq (Reaches.refl cLoop))
  exact ⟨cLoop, hreachStart, hCore⟩

theorem nested_safety_while (sigs : List Sig) (f : Func) (hw : NestedWhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  obtain ⟨cLoop, hreach, hgood⟩ := nested_while_core sigs f hw hc
  have hStart := RunGood.of_reaches hreach hgood
  intro fuel
  have hf := hStart fuel
  rw [RunGood] at hf
  cases h : run sigs fuel f.start.config with
  | stuck d =>
    rw [h] at hf
    exact hf
  | outOfFuel d => trivial
  | finished d => trivial

theorem nested_no_leaks_while (sigs : List Sig) (f : Func) (hw : NestedWhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  obtain ⟨cLoop, hreach, hgood⟩ := nested_while_core sigs f hw hc
  have hStart := RunGood.of_reaches hreach hgood
  have hf := hStart fuel
  rw [RunGood, hd] at hf
  simp only at hf
  obtain ⟨fl, hI, v, t, hv, ho⟩ := hf
  obtain ⟨e, hE, _, hA⟩ := hI
  have he : e = 0 := EnvOK.empty_total hE
  subst he
  refine ⟨v, t, fl, hv, ho, fun a => ?_⟩
  simpa using hA.iff a

theorem nested_safety_program_while (p : Program) (hp : check p = true)
    (hw : ∀ f ∈ p.funcs, NestedWhileFunc p.sigs f) :
    ∀ f ∈ p.funcs, ∀ fuel, match run p.sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro f hf
  have hres : checkResult p = .ok () := by
    unfold check at hp
    cases h : checkResult p with
    | error e => simp [h] at hp
    | ok u => rfl
  unfold checkResult at hres
  have key : ∀ (l : List Func), l.forM (checkFunc p.sigs) = .ok () →
      ∀ g ∈ l, checkFunc p.sigs g = .ok () := by
    intro l
    induction l with
    | nil =>
      intro _ g hg
      simp at hg
    | cons x xs ih =>
      intro h g hg
      simp only [List.forM, Except.bind_eq_ok'] at h
      obtain ⟨u, hx, hxs⟩ := h
      rcases List.mem_cons.mp hg with rfl | hg
      · cases u
        exact hx
      · exact ih hxs g hg
  exact nested_safety_while p.sigs f (hw f hf) (key p.funcs hres f hf)

theorem safety_while_nested (sigs : List Sig) (f : Func) (hw : WhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True :=
  nested_safety_while sigs f (WhileFunc.toNested hw) hc

theorem no_leaks_while_nested (sigs : List Sig) (f : Func) (hw : WhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  nested_no_leaks_while sigs f (WhileFunc.toNested hw) hc fuel d hd

end MosaicCore
