import MosaicCore.Proofs.ScalarDefer
import MosaicCore.Proofs.WhileRun

namespace MosaicCore

def ScalarWhileFunc (f : Func) : Prop :=
  (∀ p ∈ f.params, p.2 = Ty.int) ∧
  (∀ p ∈ f.locals, p.2.scalar = true) ∧
  (∃ tx body, f.body = Stmt.whileLoop (.var tx) body ∧
    body.scalarDefer = true ∧ tx ∈ body.vars) ∧
  f.result.scalar = true

theorem SInv.include_int {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c)
    {x : Var} {i : VarInfo} (hx : σ.lookup x = some i) (hty : i.ty = Ty.int) :
    SInv σ (x :: live) c := by
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rcases List.mem_cons.mp hy with hxy | hy
  · have hxl : σ.lookup y = some i := by
      rw [hxy]
      exact hx
    obtain ⟨_, hk⟩ := h.vals y i a hxl hlk
    rcases hk with ⟨_, k, hk⟩ | ⟨m, r, htyr, _⟩
    · have hvint : v = Val.int k := by rw [hv] at hk; exact Option.some.inj hk
      rw [hvint]
      exact CoverT.nil c σ _
    · rw [hty] at htyr
      cases m <;> simp [Mode.refTy] at htyr
  · exact h.cover y hy a v hlk hv

theorem scalar_loop_prop (sigs : List Sig) (σ : AState) (tx : Var)
    (info : PInfo) (body : Stmt) (liveOut : List Var) (rest : List Task)
    (env0 : List (Var × Addr))
    (hinfo : analyze σ (.var tx) = .ok info)
    (havail : ∃ i, σ.lookup tx = some i ∧ i.init = Init.avail)
    (hity : ∃ i, σ.lookup tx = some i ∧ i.ty = Ty.int)
    (hfree : loansConflict σ liveOut [] Mode.shared [⟨Root.frame tx, []⟩] none = false)
    (hrestLive : ∀ y ∈ rest.flatMap Task.vars, y ∈ liveOut)
    (htxBody : tx ∈ body.vars)
    (hbodyRun : SRunD sigs σ σ (body.vars ++ liveOut) body)
    (hTail : ∀ c : Config, SInv σ liveOut c → c.env = env0 → c.result = none →
      c.ks = rest → ∃ (cFin : Config) (k : Int), Reaches sigs c (cFin.withKs []) ∧
        cFin.env = [] ∧ (∀ b, cFin.mem b = none) ∧ cFin.result = some (Val.int k)) :
    ∀ (fuel : Nat) (c : Config),
      SInv σ (tx :: (body.vars ++ liveOut)) c → c.result = none → c.env = env0 →
      c.ks = Task.run (.whileLoop (.var tx) body) :: rest →
      match run sigs fuel c with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
  intro fuel
  refine Nat.strongRecOn fuel ?_
  intro n ih c hI hnone henv hks
  cases n with
  | zero => simp [run]
  | succ fuel =>
    obtain ⟨i, hi, hinit⟩ := havail
    obtain ⟨j, hj, hityj⟩ := hity
    have hij : i = j := by
      rw [hi] at hj
      exact Option.some.inj hj
    subst hij
    have hinfoEq : info = ⟨i.ty, [⟨Root.frame tx, []⟩], true, true, tx⟩ := by
      have h := hinfo
      rw [analyze_var_ok hi] at h
      exact (Except.ok.inj h).symm
    obtain ⟨a, hea⟩ := hI.addr hi
    obtain ⟨_, hk⟩ := hI.vals tx i a hi hea
    obtain ⟨k, hk⟩ : ∃ k, c.mem a = some (Val.int k) := by
      rcases hk with ⟨_, k, hk⟩ | ⟨m, r, htyr, _⟩
      · exact ⟨k, hk⟩
      · rw [hityj] at htyr
        cases m <;> simp [Mode.refTy] at htyr
    have hIout : SInv σ liveOut c := by
      refine hI.mono ?_
      intro y hy
      exact List.mem_cons_of_mem _ (List.mem_append.mpr (Or.inr hy))
    let c1 : Config := c.withKs rest
    have hI1 : SInv σ liveOut c1 := by
      simpa [c1] using SInv.withKs hIout rest
    have hres1 : (c1.result.map Val.refs).getD [] = [] := by
      simp [c1, Config.withKs, hnone]
    have hlive1 : ∀ y ∈ c1.ks.flatMap Task.vars ++ [], y ∈ liveOut := by
      intro y hy
      simp only [List.append_nil] at hy
      exact hrestLive y hy
    have hacc : accessRef c1 [] [] Mode.shared (.var tx) = some ⟨a, []⟩ := by
      exact access_var hI1.injective hI1.cover hres1 (Cover.nil c1 []) hea
        Mode.shared [] hlive1 hfree
    have hval : c.mem a = some (Val.int k) := hk
    let loopTask : Task := Task.run (.whileLoop (.var tx) body)
    let restBody : List Task := loopTask :: rest
    let cN : Config := c.withKs (Task.run body :: restBody)
    let cZ : Config := c.withKs rest
    have hstep : step sigs c = some (if k != 0 then cN else cZ) := by
      have hcEq : c = c.withKs (loopTask :: rest) := by
        rw [← hks]
        rfl
      have hstepDef : step sigs (c.withKs (loopTask :: rest)) =
          (accessRef (c.withKs rest) [] [] Mode.shared (.var tx)).bind fun r =>
            (c.mem.read r).bind fun v =>
              match v with
              | .int n => if n = 0 then some cZ else some cN
              | _ => none := by
        simp [step, stepStmt, Config.withKs, loopTask, cN, cZ]
        rfl
      rw [hcEq, hstepDef]
      have hacc' : accessRef (c.withKs rest) [] [] Mode.shared (.var tx) =
          some ⟨a, []⟩ := hacc
      rw [hacc']
      simp only [Option.bind_some]
      rw [show c.mem.read ⟨a, []⟩ = some (Val.int k) from Mem.read_root hval]
      by_cases hk0 : k = 0
      · simp [hk0]
      · have hnz : (k != 0) = true := by simp [hk0]
        simp [hk0, hnz]
    have hrun_succ : run sigs (fuel + 1) c =
        run sigs fuel (if k != 0 then cN else cZ) := by
      have hne : c.ks ≠ [] := by rw [hks]; simp
      cases hkl : c.ks with
      | nil => exact absurd hkl hne
      | cons t ts => simp only [run, hkl, hstep]
    rw [hrun_succ]
    by_cases hk0 : (k != 0) = true
    · rw [if_pos hk0]
      have hIN : SInv σ (tx :: (body.vars ++ liveOut)) cN := by
        simpa [cN, Config.withKs] using SInv.withKs hI (Task.run body :: restBody)
      have hInput : SInv σ (body.vars ++ (body.vars ++ liveOut)) cN := by
        refine hIN.mono ?_
        intro y hy
        simp only [List.mem_append, List.mem_cons] at hy ⊢
        rcases hy with hy | hy | hy
        · exact Or.inr (Or.inl hy)
        · exact Or.inr (Or.inl hy)
        · exact Or.inr (Or.inr hy)
      have hnoneN : cN.result = none := by simpa [cN] using hnone
      have hrestN : ∀ y ∈ restBody.flatMap Task.vars, y ∈ body.vars ++ liveOut := by
        intro y hy
        simp only [restBody, loopTask, List.flatMap_cons, Task.vars, Stmt.vars,
          List.mem_append, List.mem_cons] at hy
        rcases hy with (rfl | hy) | hy
        · exact List.mem_append.mpr (Or.inl htxBody)
        · exact List.mem_append.mpr (Or.inl hy)
        · exact List.mem_append.mpr (Or.inr (hrestLive y hy))
      obtain ⟨c1', hrBody, hI1', he1', hres1', _⟩ :=
        hbodyRun cN restBody hInput hnoneN hrestN
      let c1'' : Config := c1'.withKs restBody
      have hI1loop : SInv σ (tx :: (body.vars ++ liveOut)) c1' :=
        SInv.include_int hI1' hi hityj
      have hI1'' : SInv σ (tx :: (body.vars ++ liveOut)) c1'' := by
        simpa [c1''] using SInv.withKs hI1loop restBody
      have he1'' : c1''.env = env0 := by
        rw [show c1''.env = c1'.env from rfl, he1']
        exact henv
      have hres1'' : c1''.result = none := by
        simpa [c1'', Config.withKs] using hres1'
      have hks1'' : c1''.ks = Task.run (.whileLoop (.var tx) body) :: rest := by
        simp [c1'', restBody, loopTask]
      have hQ : ∀ f, f ≤ fuel →
          match run sigs f c1'' with
            | .stuck _ => False
            | .outOfFuel _ => True
            | .finished d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
        intro f hf
        exact ih f (Nat.lt_succ_of_le hf) c1'' hI1'' hres1'' he1'' hks1''
      have hreachBody : Reaches sigs cN c1'' := by
        simpa [c1'', cN, restBody, Config.withKs] using hrBody
      exact run_of_reaches_prop_bounded sigs
        (fun d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k))
        hreachBody fuel hQ fuel (Nat.le_refl fuel)
    · rw [if_neg hk0]
      have hIoutZ : SInv σ liveOut cZ := by
        simpa [cZ] using SInv.withKs hIout rest
      have henvZ : cZ.env = env0 := by
        simpa [cZ] using henv
      have hresZ : cZ.result = none := by
        simpa [cZ] using hnone
      have hksZ : cZ.ks = rest := rfl
      obtain ⟨cFin, k', hreach, hef, hmem, hresF⟩ :=
        hTail cZ hIoutZ henvZ hresZ hksZ
      have hnot := Reaches.run_not_stuck hreach rfl fuel
      cases hr : run sigs fuel cZ with
      | stuck d =>
        rw [hr] at hnot
        exact hnot
      | outOfFuel d => simp
      | finished d =>
        rw [hr] at hnot
        subst hnot
        exact ⟨by simpa using hmem, k', by simpa using hresF⟩

theorem scalar_while_runs (sigs : List Sig) (f : Func) (hs : ScalarWhileFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | .outOfFuel _ => True
      | .finished d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
  obtain ⟨hpar, hloc, ⟨tx, body, hbodyEq, hbodySD, htxBody⟩, hresScalar⟩ := hs
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, hext, σfin, hex, _⟩ := hc
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  let later : List Var := f.body.vars ++ f.result.vars
  let L0 : List Var := (f.locals.flatMap fun p => p.2.vars) ++ later
  let b00 : Builder := ⟨fun _ => none, 0, []⟩
  have hI00 : SInv [] L0 (b00.cfg []) :=
    ⟨rfl, List.nodup_nil, List.nodup_nil, fun y i a h => by simp [List.lookup] at h,
      fun y _ a v h => by simp [Builder.cfg] at h,
      fun b => by simp [Builder.cfg, b00], fun b _ => rfl⟩
  have hI0 := start_params_s L0 f.params hpar [] [] b00 σ0 hI00 hpf
  rcases hstart : bindStartParams f.params b00 [] with ⟨b0, env0⟩
  rw [hstart] at hI0
  simp only at hI0
  have hc0 : f.start.config =
      (b0.cfg env0).withKs (Task.run f.toStmt :: exitsOf env0) := by
    simp [Func.start, hstart, Builder.cfg, exitsOf, b00, Config.withKs]
  obtain ⟨cK, hrL, hIK, hresK⟩ := run_locals_s sigs later
    (Stmt.seq f.body (Stmt.ret f.result)) (by simp [Stmt.vars, later])
    f.locals σ0 σ1 (b0.cfg env0) h1 hloc hI0 rfl
  rw [hbodyEq] at h2
  obtain ⟨hσ2, info, σb, hinfo, havailRoot, hty, hfree, hcb, hdec⟩ := whileLoop_inv h2
  subst σ2
  have hσb : σb = σ1 := of_decide_eq_true hdec
  have hcb' : checkStmt sigs σ1 (body.vars ++ f.result.vars) body = .ok σ1 := by
    simpa [hσb] using hcb
  obtain ⟨li, hli, hliTy, hinfoEq⟩ : ∃ (li : VarInfo), σ1.lookup tx = some li ∧ li.ty = Ty.int ∧
      info = ⟨li.ty, [⟨Root.frame tx, []⟩], true, true, tx⟩ := by
    cases hlk : σ1.lookup tx with
    | none =>
      unfold analyze at hinfo
      rw [hlk] at hinfo
      simp at hinfo
    | some li =>
      have ha := analyze_var_ok hlk
      rw [ha] at hinfo
      have hiEq := (Except.ok.inj hinfo).symm
      have hliTy : li.ty = Ty.int := by
        simpa [hiEq] using hty
      exact ⟨li, rfl, hliTy, hiEq⟩
  have hroot : info.root = tx := by
    rw [hinfoEq]
  have havail : ∃ i, σ1.lookup tx = some i ∧ i.init = Init.avail := by
    obtain ⟨i, hi, hinit⟩ := havailRoot
    rw [hroot] at hi
    exact ⟨i, hi, hinit⟩
  have hity : ∃ i, σ1.lookup tx = some i ∧ i.ty = Ty.int := ⟨li, hli, hliTy⟩
  have hfree' : loansConflict σ1 f.result.vars [] Mode.shared
      [⟨Root.frame tx, []⟩] none = false := by
    simpa [hinfoEq] using hfree
  have hbodyRun : SRunD sigs σ1 σ1 (body.vars ++ f.result.vars) body :=
    run_scalarDefer sigs body (body.vars ++ f.result.vars) σ1 σ1 hbodySD hcb'
  let restL : List Task := Task.run (.ret f.result) :: exitsOf cK.env
  let loopStmt : Stmt := Stmt.whileLoop (.var tx) body
  let cLoop : Config := cK.withKs (Task.run loopStmt :: restL)
  have hTail : ∀ c : Config, SInv σ1 f.result.vars c → c.env = cK.env →
      c.result = none → c.ks = restL →
      ∃ (cFin : Config) (k : Int), Reaches sigs c (cFin.withKs []) ∧ cFin.env = [] ∧
        (∀ b, cFin.mem b = none) ∧ cFin.result = some (Val.int k) := by
    intro c hI henv hnone hks
    obtain ⟨k, hrRet, hIret⟩ := run_ret_s sigs σ1 f.result r c (exitsOf c.env)
      hresScalar h3 hext hI hnone (by
        intro y hy
        obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
        obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
        simp [Task.vars] at hyt)
    let cResult : Config := { c with result := some (Val.int k) }
    obtain ⟨cFin, hrEx, hef, hmem, hresF, _⟩ :=
      exits_run_s sigs σ1 cResult hIret (by simp [cResult, Val.refs])
    have hks' : c.ks = Task.run (.ret f.result) :: exitsOf c.env := by
      rw [henv]
      simpa [restL] using hks
    have hcWith : c.withKs (Task.run (.ret f.result) :: exitsOf c.env) = c := by
      rw [← hks']
      rfl
    rw [hcWith] at hrRet
    exact ⟨cFin, k, Reaches.trans hrRet hrEx, hef, hmem, by simpa [cResult] using hresF⟩
  have hrestLive : ∀ y ∈ restL.flatMap Task.vars, y ∈ f.result.vars := by
    intro y hy
    obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
    rcases List.mem_cons.mp ht with rfl | ht
    · simpa [Task.vars, Stmt.vars] using hyt
    · obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
      simp [Task.vars] at hyt
  have hloopGood : ∀ (fuel : Nat) (c : Config),
      SInv σ1 (tx :: (body.vars ++ f.result.vars)) c → c.result = none →
      c.env = cK.env → c.ks = Task.run loopStmt :: restL →
      match run sigs fuel c with
        | .stuck _ => False
        | .outOfFuel _ => True
        | .finished d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
    scalar_loop_prop sigs σ1 tx info body f.result.vars restL cK.env
      hinfo havail hity hfree' hrestLive htxBody hbodyRun hTail
  have hseq : step sigs (cK.withKs
      (Task.run (Stmt.seq f.body (Stmt.ret f.result)) :: exitsOf cK.env)) = some cLoop := by
    simp [loopStmt, cLoop, restL, hbodyEq, step, stepStmt, Config.withKs]
  have hreachStart : Reaches sigs f.start.config cLoop := by
    rw [hc0, show f.toStmt =
      f.locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc)
        (Stmt.seq f.body (Stmt.ret f.result)) by simp [Func.toStmt]]
    exact Reaches.trans hrL (Reaches.step hseq (Reaches.refl cLoop))
  have hIloop : SInv σ1 (tx :: (body.vars ++ f.result.vars)) cLoop := by
    have hl : later = tx :: (body.vars ++ f.result.vars) := by
      simp [later, hbodyEq, Stmt.vars, Place.root]
    simpa [hl, cLoop] using SInv.withKs hIK (Task.run loopStmt :: restL)
  have hresLoop : cLoop.result = none := by
    simpa [cLoop, Config.withKs] using hresK
  have henvLoop : cLoop.env = cK.env := rfl
  have hksLoop : cLoop.ks = Task.run loopStmt :: restL := rfl
  intro fuel
  exact run_of_reaches_prop_bounded sigs
    (fun d => (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k))
    hreachStart fuel (fun f _ => hloopGood f cLoop hIloop hresLoop henvLoop hksLoop)
    fuel (Nat.le_refl fuel)

theorem safety_scalar_while (sigs : List Sig) (f : Func) (hs : ScalarWhileFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  have h := scalar_while_runs sigs f hs hc fuel
  cases hrun : run sigs fuel f.start.config with
  | stuck d =>
    rw [hrun] at h
    exact h
  | outOfFuel d => simp
  | finished d => simp

theorem no_leaks_scalar_while (sigs : List Sig) (f : Func) (hs : ScalarWhileFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
  have h := scalar_while_runs sigs f hs hc fuel
  rw [hd] at h
  exact h

theorem execute_ok_scalar_while (sigs : List Sig) (f : Func) (hs : ScalarWhileFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel := by
  have hext : f.start.external = [] := by
    unfold Func.start
    simp only
    rw [start_external f.params (fun p hp => by rw [hs.1 p hp]; simp [Ty.hasBorrow])]
  have hrun := scalar_while_runs sigs f hs hc fuel
  simp only [execute, hext]
  cases hr : run sigs fuel f.start.config with
  | stuck d => rw [hr] at hrun; exact absurd hrun (by simp)
  | outOfFuel d => right; rfl
  | finished d =>
    left
    rw [hr] at hrun
    rcases hrun with ⟨hm, k, hk⟩
    simp [Config.classify, hk, Config.liveCells, hm, Val.refAddrs, Val.refs, ownedCells]

end MosaicCore
