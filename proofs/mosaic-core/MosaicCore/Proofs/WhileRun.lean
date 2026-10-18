import MosaicCore.Proofs.TryDefer
import MosaicCore.Proofs.FragCompat
import MosaicCore.Proofs.ScalarExpr
import MosaicCore.Proofs.StmtCond
import MosaicCore.Proofs.Safety

namespace MosaicCore

def WhileFunc (sigs : List Sig) (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧
  (∀ p ∈ f.locals, p.2.fragOK sigs = true) ∧
  (∃ tx body, f.body = Stmt.whileLoop (.var tx) body ∧ body.tryOK sigs = true) ∧
  f.result.fragOK sigs = true

theorem run_succ_of_step {sigs : List Sig} {c c' : Config}
    (h : step sigs c = some c') (fuel : Nat) :
    run sigs (fuel + 1) c = run sigs fuel c' := by
  have hne : c.ks ≠ [] := by
    intro hnil
    unfold step at h
    simp [hnil] at h
  simp [run, hne, h]

theorem run_of_reaches_prop_bounded (sigs : List Sig) (P : Config → Prop) :
    ∀ {c c' : Config}, Reaches sigs c c' → ∀ K,
      (∀ fuel, fuel ≤ K → match run sigs fuel c' with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => P d) →
      ∀ fuel, fuel ≤ K → match run sigs fuel c with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => P d := by
  intro c c' hr
  induction hr with
  | refl =>
    intro K hc fuel hf
    exact hc fuel hf
  | @step c0 c1 c2 hs hr ih =>
    intro K hc fuel hf
    cases fuel with
    | zero => simp [run]
    | succ f =>
      have hf' : f ≤ K := Nat.le_of_succ_le hf
      cases hks : c0.ks with
      | nil =>
        unfold step at hs
        simp [hks] at hs
      | cons t ts =>
        simp only [run, hks, hs]
        exact ih K hc f hf'

theorem tail_reaches (sigs : List Sig) (f : Func) (σ : AState)
    (env0 : List (Var × Addr)) (r : Typed) (σfin : AState)
    (h3 : checkExpr sigs σ [] [] f.result = .ok r)
    (hres : f.result.fragOK sigs = true)
    (hex : exitAll r.state r.loans (r.state.map Prod.fst) = .ok σfin)
    (c : Config) (hI : Inv σ c 0) (henv : c.env = env0) (hnone : c.result = none) :
    ∃ cFin fl, Reaches sigs (c.withKs
        (Task.run (.ret f.result) :: env0.map fun p => Task.exitScope p.2))
      (cFin.withKs []) ∧ Inv [] cFin fl ∧ ResOwn cFin fl := by
  obtain ⟨ca, fla, hra, hIa, hea, howna, _⟩ :=
    run_ret sigs σ f.result r hres h3 c (env0.map fun p => Task.exitScope p.2) hI hnone
  have hresa : (ca.result.map Val.refs).getD [] = [] := by
    obtain ⟨v, t, hv, ho⟩ := howna
    rw [hv]
    exact Owns.refs ho
  obtain ⟨cz, hrz, hIz, hez, hresz, _, hfrz⟩ :=
    exits_run sigs r.loans env0 r.state σfin ca fla hIa
      (by rw [hea]; exact henv) hresa hex
  have hσfin : σfin = [] := by
    obtain ⟨ez, hEz, _, _⟩ := hIz
    have hk := hEz.keys
    rw [hez] at hk
    cases σfin with
    | nil => rfl
    | cons e rest => simp at hk
  subst hσfin
  refine ⟨cz.withKs [], fla, ?_, Inv.withKs hIz [], ?_⟩
  · exact Reaches.trans hra hrz
  · obtain ⟨v, t, hv, ho⟩ := howna
    refine ⟨v, t, ?_, Owns.frame ho (fun b hb => hfrz b hb)⟩
    rw [Config.withKs_result, hresz]
    exact hv


theorem bindLocals_reach (sigs : List Sig) (LV : List Var) :
    ∀ (locals : List (Var × Expr)) (σ σ1 : AState) (inner : Stmt) (c : Config),
      bindLocals sigs LV locals σ = .ok σ1 →
      (∀ p ∈ locals, p.2.fragOK sigs = true) →
      Inv σ c 0 → c.result = none → c.defers = [] →
      ∃ c1, Reaches sigs
          (c.withKs (Task.run (locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner) ::
            c.env.map fun p => Task.exitScope p.2))
          (c1.withKs (Task.run inner :: c1.env.map fun p => Task.exitScope p.2)) ∧
        Inv σ1 c1 0 ∧ c1.result = none ∧ c1.defers = c.defers
  | [], σ, σ1, inner, c, hbl, _, hI, hres, _ => by
    have hσ : σ1 = σ := by
      simpa [bindLocals, pure, Except.pure] using hbl.symm
    subst σ1
    exact ⟨c, Reaches.refl _, hI, hres, rfl⟩
  | (x, e) :: restLocals, σ, σ1, inner, c, hbl, hnb, hI, hres0, hdef0 => by
    obtain ⟨hnone, t, ht, hbl'⟩ := bindLocals_cons_inv hbl
    have hI0 : Inv σ c 0 := hI
    have hR := Inv.noRefs hI0 (by rw [hres0]; rfl)
    obtain ⟨envC, hE, hN, hA⟩ := hI0
    let body : Stmt := restLocals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner
    let rest : List Task := c.env.map fun p => Task.exitScope p.2
    obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', _⟩ :=
      eval_okF sigs e σ ((restLocals.flatMap fun (_, e') => e'.vars) ++ LV) [] t ht
        (hnb (x, e) (List.mem_cons_self ..))
        (c.withKs (Task.run body :: rest)) [] envC 0 hE hN
        (hA.withKs _ |>.congr (Cnt.ext fun y => by simp)) (hR.withKs _)
    have hN' : NodupKeys t.state := nodup_of_env hE hE' hN
    have hfree := hA'.free_next
    simp only [Config.withMN_next, Cnt.add_apply] at hfree
    let m1 := p.mem.set p.next (some p.value)
    let c1 : Config := (c.withMN m1 (p.next + 1)).withEnv ((x, p.next) :: c.env)
    let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
    have hm1 : ∀ b, b ≠ p.next → m1 b = p.mem b := fun b hb => by simp [m1, hb]
    have hEnew : EnvOK m1 ((x, entry) :: t.state) ((x, p.next) :: c.env)
        (Cnt.one p.next + nv + envC') := by
      refine EnvOK.cons x entry p.next nv envC' _ t.state c.env
        ⟨p.value, by simp [m1], ?_⟩ ?_ rfl
      · exact Owns.frame hown (fun b hb => hm1 b (fun e => by subst e; omega))
      · exact hE'.frame (fun b hb => hm1 b (fun e => by subst e; omega))
    have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hEnew hR.2
    have hAc : Acct c1 ((Cnt.one p.next + nv + envC') + 0 + nc) := by
      have := hA'.alloc (c' := c1) (v := p.value) rfl rfl
      exact this.congr (Cnt.ext fun y => by simp <;> omega)
    have hN1 : NodupKeys ((x, entry) :: t.state) := by
      have hk := lookup_none_not_mem (σ := σ) (by simpa using hnone)
      have hk' : x ∉ t.state.map Prod.fst := by
        have k1 : t.state.map Prod.fst = c.env.map Prod.fst := hE'.keys
        rw [k1, ← hE.keys]
        exact hk
      unfold NodupKeys at hN' ⊢
      simp only [List.map_cons, List.nodup_cons]
      exact ⟨hk', hN'⟩
    have hstep : step sigs
        (c.withKs (Task.run (.letIn x e body) :: rest)) =
        some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.run body ::
          Task.exitScope p.next :: rest)) := by
      have hdef : step sigs
          (c.withKs (Task.run (.letIn x e body) :: rest)) =
          (evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] e).bind fun p =>
            some (((c.withMN (p.mem.set p.next (some p.value)) (p.next + 1)).withEnv
              ((x, p.next) :: c.env)).withKs
                (p.consumed.map Task.consumeVal ++ Task.run body ::
                  Task.exitScope p.next :: rest)) := rfl
      rw [hdef, hev]
      rfl
    have hOL : OwnsList c1.mem p.consumed nc :=
      OwnsList.frame hcons (fun b hb => hm1 b (fun e => by subst e; omega))
    have hc1 := consume_list_ok sigs p.consumed nc c1
      (Task.run body :: Task.exitScope p.next :: rest) hOL hR1
      (fun b => by have := hAc.le b; simp at this; omega)
    let c2 := c1.withMem (c1.mem.erase nc)
    have hE2 : EnvOK c2.mem ((x, entry) :: t.state) c2.env
        (Cnt.one p.next + nv + envC') :=
      hEnew.frame (fun b hb => by
        have := hAc.le b
        simp [c2, c1, Mem.erase_apply]
        simp at this hb
        omega)
    have hI2 : Inv ((x, entry) :: t.state) c2 0 :=
      ⟨Cnt.one p.next + nv + envC', hE2, hN1,
        (hAc.erase (c' := c2) (tot := Cnt.one p.next + nv + envC') rfl rfl).congr
          (Cnt.ext fun y => by simp)⟩
    have hres2 : c2.result = none := by simpa [c2, c1] using hres0
    have hdef2 : c2.defers = c.defers := by rfl
    have hdefc2 : c2.defers = [] := by
      rw [hdef2]
      exact hdef0
    obtain ⟨c3, hreach3, hI3, hres3, hdef3⟩ :=
      bindLocals_reach sigs LV restLocals ((x, entry) :: t.state) σ1 inner c2 hbl'
        (fun q hq => hnb q (List.mem_cons_of_mem _ hq)) hI2 hres2 hdefc2
    have hreach : Reaches sigs
        (c.withKs (Task.run (Stmt.letIn x e body) :: rest))
        (c3.withKs (Task.run inner :: c3.env.map fun p => Task.exitScope p.2)) := by
      refine Reaches.step hstep (Reaches.trans hc1 ?_)
      simpa [c2, c1, body, rest] using hreach3
    refine ⟨c3, ?_, hI3, hres3, by rw [hdef3, hdef2]⟩
    simpa [body, rest, c1, c2] using hreach

theorem loop_prop (sigs : List Sig) (σ : AState) (tx : Var)
    (info : PInfo) (loopBody : Stmt) (rest : List Task) (env0 : List (Var × Addr))
    (hinfo : analyze σ (.var tx) = .ok info)
    (havail : ∃ i, σ.lookup tx = some i ∧ i.init = Init.avail)
    (hty : info.ty = Ty.int)
    (hbodyRun : RunSpecT sigs σ σ loopBody)
    (hTail : ∀ c : Config, Inv σ c 0 → c.env = env0 → c.result = none →
      c.defers = [] →
      ∃ cFin fl, Reaches sigs (c.withKs rest) (cFin.withKs []) ∧
        Inv [] cFin fl ∧ ResOwn cFin fl) :
    ∀ (fuel : Nat) (c : Config),
      Inv σ c 0 → c.result = none → c.defers = [] → c.env = env0 →
      c.ks = Task.run (.whileLoop (.var tx) loopBody) :: rest →
      match run sigs fuel c with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
  intro fuel
  refine Nat.strongRecOn fuel ?_
  intro n ih c hI hnone hdef henv hks
  have hI0 : Inv σ c 0 := hI
  have hR0 : NoRefs c := Inv.noRefs hI0 (by rw [hnone]; rfl)
  have hR : NoRefs (c.withKs rest) := hR0.withKs rest
  obtain ⟨envC, hE, hN, hA⟩ := hI0
  cases n with
  | zero => simp [run]
  | succ fuel =>
    obtain ⟨i, hi_tx, hinit⟩ := havail
    obtain ⟨j, hj, hshape⟩ : ∃ j, σ.lookup tx = some j ∧
        info = ⟨j.ty, [⟨Root.frame tx, []⟩], true, true, tx⟩ := by
      cases hlk : σ.lookup tx with
      | none =>
        unfold analyze at hinfo
        rw [hlk] at hinfo
        simp at hinfo
      | some j =>
        have hv := analyze_var_ok hlk
        rw [hv] at hinfo
        refine ⟨j, rfl, ?_⟩
        simpa using hinfo.symm
    have hij : j = i := by
      rw [hi_tx] at hj
      exact (Option.some.inj hj).symm
    have hi_int : i.ty = Ty.int := by
      rw [hshape] at hty
      rw [hij] at hty
      exact hty
    obtain ⟨a, nv, ctx, ha, hv, _, _⟩ := hE.split hN hi_tx
    obtain ⟨w, hw, hown⟩ := hv.avail hinit
    rw [hi_int] at hown
    obtain ⟨k, hk⟩ := Owns.int_value hown
    rw [hk] at hw
    have hresolve : resolve (c.withKs rest) [] (.var tx) = some (⟨a, []⟩, false) := by
      simp [resolve, ha]
    have hacc : accessRef (c.withKs rest) [] [] Mode.shared (.var tx) = some ⟨a, []⟩ :=
      accessRef_ok hR hresolve [] Mode.shared
    let loopTask : Task := Task.run (.whileLoop (.var tx) loopBody)
    let cN : Config := { c with ks := Task.run loopBody :: loopTask :: rest }
    let cZ : Config := { c with ks := rest }
    have hstep : step sigs c = some (if k != 0 then cN else cZ) := by
      have hstepDef : step sigs (c.withKs (loopTask :: rest)) =
          (accessRef (c.withKs rest) [] [] Mode.shared (.var tx)).bind fun r =>
            (c.mem.read r).bind fun v =>
              match v with
              | .int n => if n = 0 then some cZ else some cN
              | _ => none := by
        simp [step, stepStmt, Config.withKs, loopTask, cN, cZ]
        rfl
      have hcEq : c = c.withKs (loopTask :: rest) := by
        rw [← hks]
        rfl
      rw [hcEq, hstepDef, hacc]
      simp only [Option.bind_some]
      rw [show c.mem.read ⟨a, []⟩ = some (Val.int k) from Mem.read_root hw]
      by_cases hk0 : k = 0
      · simp [hk0]
      · simp [hk0]
    have hrun_succ : run sigs (fuel + 1) c =
        run sigs fuel (if k != 0 then cN else cZ) := by
      have hne : c.ks ≠ [] := by rw [hks]; simp
      cases hkl : c.ks with
      | nil => exact absurd hkl hne
      | cons t ts => simp only [run, hkl, hstep]
    rw [hrun_succ]
    by_cases hk0 : (k != 0) = true
    · rw [if_pos hk0]
      have hNinv : Inv σ cN 0 := Inv.withParts hI rfl rfl rfl
      have hNres : (cN.result.map Val.refs).getD [] = [] := by
        rw [show cN.result = none from hnone]
        rfl
      have hDefN : DefersInv σ cN.defers := by
        have hNdef : cN.defers = [] := by
          rw [show cN.defers = c.defers from rfl, hdef]
        rw [hNdef]
        exact DefersInv.nil σ
      rcases hbodyRun cN (loopTask :: rest) hNinv hNres hnone hDefN with
        ⟨c1, hr1, hI1, he1, hres1, hde1, _⟩ |
        ⟨cR, hrR, hIR, _, hdeR, hksR, v, t, hvR, hOwnR⟩
      · let c1' : Config := c1.withKs (loopTask :: rest)
        have hI1' : Inv σ c1' 0 := Inv.withKs hI1 _
        have he1' : c1'.env = env0 := by
          rw [show c1'.env = c1.env from rfl, he1]
          exact henv
        have hres1none : c1'.result = none := hres1
        have hdef1' : c1'.defers = [] := by
          rw [show c1'.defers = c1.defers from rfl, hde1]
          exact hdef
        have hks1' : c1'.ks = Task.run (.whileLoop (.var tx) loopBody) :: rest := rfl
        have hQ : ∀ fuel', fuel' ≤ fuel → match run sigs fuel' c1' with
            | .stuck _ => False
            | .outOfFuel _ => True
            | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
          intro fuel' hle
          exact ih fuel' (Nat.lt_succ_of_le hle) c1' hI1' hres1none hdef1' he1' hks1'
        exact run_of_reaches_prop_bounded sigs
          (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl)
          hr1 fuel hQ fuel (Nat.le_refl fuel)
      · have hQ : ∀ fuel', fuel' ≤ fuel → match run sigs fuel' cR with
            | .stuck _ => False
            | .outOfFuel _ => True
            | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
          intro fuel' _
          cases fuel' with
          | zero => simp [run]
          | succ m =>
            have hrunR : run sigs (m + 1) cR = .finished cR := by
              simp [run, hksR]
            rw [hrunR]
            exact ⟨0, hIR, v, t, hvR, hOwnR⟩
        exact run_of_reaches_prop_bounded sigs
          (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl)
          hrR fuel hQ fuel (Nat.le_refl fuel)
    · have hkzero : (k != 0) = false := by
        cases h : (k != 0) <;> simp_all
      rw [if_neg hk0]
      obtain ⟨cFin, flF, hreach, hInvFin, hOwnFin⟩ :=
        hTail cZ (Inv.withParts hI rfl rfl rfl) henv hnone hdef
      have hreachZ : Reaches sigs cZ (cFin.withKs []) := hreach
      have hnot := Reaches.run_not_stuck hreachZ rfl fuel
      cases hr : run sigs fuel cZ with
      | stuck d =>
        rw [hr] at hnot
        simp at hnot
      | outOfFuel d => simp
      | finished d =>
        rw [hr] at hnot
        subst hnot
        have hOwnFin' : ResOwn (cFin.withKs []) flF := by
          obtain ⟨v, t, hv, ho⟩ := hOwnFin
          exact ⟨v, t, hv, ho⟩
        exact ⟨flF, Inv.withKs hInvFin [], hOwnFin'⟩

theorem while_run_core (sigs : List Sig) (f : Func) (hw : WhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ cLoop : Config, Reaches sigs f.start.config cLoop ∧
      ∀ fuel, match run sigs fuel cLoop with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => ∃ fl, Inv [] d fl ∧ ResOwn d fl := by
  obtain ⟨hpar, hlocFrag, ⟨tx, body, hbodyEq, hbodyFrag⟩, hresFrag⟩ := hw
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, _, σfin, hex, _⟩ := hc
  rw [hbodyEq] at h2
  obtain ⟨hσ2, info, σb, hinfo, havailRoot, hty, _, hcb, hdec⟩ := whileLoop_inv h2
  subst σ2
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  obtain ⟨e0, hE0, hN0, hA0⟩ := start_params f.params hpar [] []
    ⟨fun _ => none, 0, []⟩ 0 σ0
    EnvOK.nil (by simp [NodupKeys]) (by simpa [Builder.cfg] using empty_acct) hpf
  rcases hstart : bindStartParams f.params ⟨fun _ => none, 0, []⟩ [] with ⟨b0, env0⟩
  rw [hstart] at hE0 hA0
  simp only at hE0 hA0
  let cBase : Config := b0.cfg env0
  have hc0 : f.start.config = cBase.withKs
      (Task.run f.toStmt :: env0.map fun p => Task.exitScope p.2) := by
    simp [cBase, Func.start, hstart, Builder.cfg, Config.withKs]
  have hIbase : Inv σ0 cBase 0 :=
    ⟨e0, hE0, hN0, hA0.congr (Cnt.ext fun y => by simp)⟩
  let inner : Stmt := Stmt.seq (Stmt.whileLoop (.var tx) body) (.ret f.result)
  have hto : f.toStmt = f.locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner := by
    simp [Func.toStmt, hbodyEq, inner]
  obtain ⟨c1, hreachLocals, hI1, hres1, hdef1⟩ :=
    bindLocals_reach sigs (f.body.vars ++ f.result.vars) f.locals σ0 σ1 inner cBase
      h1 (fun p hp => hlocFrag p hp) hIbase rfl rfl
  have hσb : σb = σ1 := of_decide_eq_true hdec
  have hcb' : checkStmt sigs σ1 (body.vars ++ f.result.vars) body = .ok σ1 := by
    simpa [hσb] using hcb
  have hbodyRun : RunSpecT sigs σ1 σ1 body :=
    run_try sigs body σ1 (body.vars ++ f.result.vars) σ1 hcb' hbodyFrag
  have hroot : info.root = tx := by
    cases hlk : σ1.lookup tx with
    | none =>
      unfold analyze at hinfo
      rw [hlk] at hinfo
      simp at hinfo
    | some j =>
      rw [analyze_var_ok hlk] at hinfo
      have hEq : (⟨j.ty, [⟨Root.frame tx, []⟩], true, true, tx⟩ : PInfo) = info := by
        simpa using hinfo
      rw [← hEq]
  have havail : ∃ i, σ1.lookup tx = some i ∧ i.init = Init.avail := by
    obtain ⟨i, hi, hinit⟩ := havailRoot
    rw [hroot] at hi
    exact ⟨i, hi, hinit⟩
  let restL : List Task :=
    Task.run (.ret f.result) :: c1.env.map fun p => Task.exitScope p.2
  have hTail : ∀ c : Config, Inv σ1 c 0 → c.env = c1.env → c.result = none →
      c.defers = [] →
      ∃ cFin fl, Reaches sigs (c.withKs restL) (cFin.withKs []) ∧
        Inv [] cFin fl ∧ ResOwn cFin fl := by
    intro c hI henv hnone _
    exact tail_reaches sigs f σ1 c1.env r σfin h3 hresFrag hex c hI henv hnone
  let cLoop : Config := c1.withKs (Task.run (.whileLoop (.var tx) body) :: restL)
  have hseq : step sigs (c1.withKs
      (Task.run inner :: c1.env.map fun p => Task.exitScope p.2)) = some cLoop := by
    simp [inner, cLoop, restL, step, stepStmt, Config.withKs]
  have hreachStart : Reaches sigs f.start.config cLoop := by
    rw [hc0, hto]
    exact Reaches.trans hreachLocals (Reaches.step hseq (Reaches.refl cLoop))
  refine ⟨cLoop, hreachStart, ?_⟩
  intro fuel
  have hIloop : Inv σ1 cLoop 0 := Inv.withKs hI1 _
  have hnoneLoop : cLoop.result = none := by
    simpa [cLoop, Config.withKs] using hres1
  have hdef1' : c1.defers = [] := by
    simpa [cBase, Builder.cfg] using hdef1
  have hdefLoop : cLoop.defers = [] := by
    simpa [cLoop, Config.withKs] using hdef1'
  exact loop_prop sigs σ1 tx info body restL c1.env hinfo havail hty hbodyRun hTail
    fuel cLoop hIloop hnoneLoop hdefLoop rfl rfl

theorem safety_while (sigs : List Sig) (f : Func) (hw : WhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  obtain ⟨cLoop, hreach, hrun⟩ := while_run_core sigs f hw hc
  intro fuel
  have hQ : ∀ fuel', fuel' ≤ fuel → match run sigs fuel' cLoop with
      | .stuck _ => False
      | .outOfFuel _ => True
      | .finished _ => True := by
    intro fuel' _
    cases h : run sigs fuel' cLoop with
    | stuck d =>
      have hh := hrun fuel'
      rw [h] at hh
      exact hh
    | outOfFuel d => trivial
    | finished d => trivial
  have hb := run_of_reaches_prop_bounded sigs (fun _ => True) hreach fuel hQ fuel
    (Nat.le_refl fuel)
  cases hout : run sigs fuel f.start.config with
  | stuck d =>
    rw [hout] at hb
    exact hb
  | outOfFuel d => trivial
  | finished d => trivial

theorem no_leaks_while (sigs : List Sig) (f : Func) (hw : WhileFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  obtain ⟨cLoop, hreach, hrun⟩ := while_run_core sigs f hw hc
  have hP := run_of_reaches_prop_bounded sigs
    (fun d => ∃ fl, Inv [] d fl ∧ ResOwn d fl)
    hreach fuel (fun fuel' _ => hrun fuel') fuel (Nat.le_refl fuel)
  rw [hd] at hP
  simp only at hP
  obtain ⟨fl, hI, v, t, hv, ho⟩ := hP
  obtain ⟨e, hE, _, hA⟩ := hI
  have he : e = 0 := EnvOK.empty_total hE
  subst he
  refine ⟨v, t, fl, hv, ho, fun a => ?_⟩
  simpa using hA.iff a

theorem safety_program_while (p : Program) (hp : check p = true)
    (hw : ∀ f ∈ p.funcs, WhileFunc p.sigs f) :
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
  exact safety_while p.sigs f (hw f hf) (key p.funcs hres f hf)

end MosaicCore
