import MosaicCore.Proofs.ScalarSafety
import MosaicCore.Proofs.TryDefer

namespace MosaicCore

def Stmt.scalarDefer : Stmt → Bool
  | .deferIn cleanup body => cleanup.cleanupOK && body.scalar
  | .errDeferIn cleanup body => cleanup.cleanupOK && body.scalar
  | .seq a b => a.scalarDefer && b.scalarDefer
  | s => s.scalar

def ScalarDeferFunc (f : Func) : Prop :=
  (∀ p ∈ f.params, p.2 = Ty.int) ∧ (∀ p ∈ f.locals, p.2.scalar = true) ∧
    f.body.scalarDefer = true ∧ f.result.scalar = true

def SRunD (sigs : List Sig) (σ σ' : AState) (live : List Var) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task), SInv σ (s.vars ++ live) c → c.result = none →
    (∀ y ∈ rest.flatMap Task.vars, y ∈ live) →
      ∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧ SInv σ' live c' ∧
        c'.env = c.env ∧ c'.result = none ∧ c'.defers = c.defers

theorem run_seq_d (sigs : List Sig) (σ σ1 σ' : AState) (live : List Var) (a b : Stmt)
    (ha : SRunD sigs σ σ1 (b.vars ++ live) a) (hb : SRunD sigs σ1 σ' live b) :
    SRunD sigs σ σ' live (.seq a b) := by
  intro c rest hI hres hrest
  obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ := ha c (Task.run b :: rest)
    (hI.mono fun y hy => by simp [Stmt.vars] at hy ⊢; exact hy) hres
    (fun y hy => by
      simp only [List.flatMap_cons, List.mem_append, Task.vars] at hy
      rcases hy with hy | hy
      · exact List.mem_append.mpr (Or.inl hy)
      · exact List.mem_append.mpr (Or.inr (hrest y hy)))
  obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ := hb c1 rest hI1 hres1 hrest
  exact ⟨c2, Reaches.step (step_run_seq sigs c rest a b) (Reaches.trans hr1 hr2), hI2,
    by rw [he2, he1], hres2, by rw [hde2, hde1]⟩

theorem cleanupOK_scalar : ∀ {s : Stmt}, s.cleanupOK = true → s.scalar = true := by
  intro s
  induction s with
  | skip => intro _; rfl
  | seq a b iha ihb =>
    intro h
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at h
    simp [Stmt.scalar, iha h.1, ihb h.2]
  | assign target value =>
    intro h
    cases target <;> cases value <;> simp [Stmt.cleanupOK] at h
    simp [Stmt.scalar, Expr.scalar]
  | _ => intro h; simp [Stmt.cleanupOK] at h

theorem scalar_core_eq_vars : ∀ {s : Stmt}, s.cleanupOK = true → s.vars = s.cleanupVars := by
  intro s
  induction s with
  | skip => intro _; rfl
  | seq a b iha ihb =>
    intro h
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at h
    simp [Stmt.vars, Stmt.cleanupVars, iha h.1, ihb h.2]
  | assign target value =>
    intro h
    cases target <;> cases value <;> simp [Stmt.cleanupOK] at h
    simp [Stmt.vars, Stmt.cleanupVars, Place.root, Expr.vars]
  | _ => intro h; simp [Stmt.cleanupOK] at h

theorem cleanupVars_of_check {s : Stmt} {σ : AState} {live : List Var}
    (hok : s.cleanupOK = true) (hc : checkStmt sigs σ live s = .ok σ) : CleanOK σ s :=
  (cleanup_check_spec sigs s σ σ live hok hc).2.1

theorem run_plain_scalar (sigs : List Sig) (s : Stmt) (live : List Var) (σ σ' : AState)
    (hs : s.scalar = true) (hc : checkStmt sigs σ live s = .ok σ') : SRunD sigs σ σ' live s := by
  intro c rest hI hres hrest
  obtain ⟨c', hr, hI', he, hres', hde'⟩ := run_stmt_s sigs s σ live σ' hs hc c rest hI hres hrest
  exact ⟨c', hr, hI', he, hres', hde'⟩

theorem SInv.add_cleanup {σ : AState} {live live0 : List Var} {c : Config}
    {s : Stmt} (h : SInv σ live0 c) (hclean : CleanOK σ s)
    (hlive : live = s.vars ++ live0) : SInv σ live c := by
  subst hlive
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rw [List.mem_append] at hy
  rcases hy with hyS | hy0
  · have hyc : y ∈ s.cleanupVars := by
      rw [← scalar_core_eq_vars hclean.1]
      exact hyS
    obtain ⟨j, hj, hty⟩ := hclean.2 y hyc
    obtain ⟨i, hi⟩ := h.info hlk
    have hij : i = j := lookup_unique σ y i j hi hj
    subst hij
    obtain ⟨_, hcase⟩ := h.vals y i a hi hlk
    rcases hcase with ⟨_, k, hk⟩ | ⟨m, r, htyr, _⟩
    · have hvint : v = Val.int k := by rw [hv] at hk; exact Option.some.inj hk
      rw [hvint]
      exact CoverT.nil c σ (σ.loansOf y)
    · rw [hty] at htyr
      cases m <;> simp [Mode.refTy] at htyr
  · exact h.cover y hy0 a v hlk hv

theorem run_defer_scalar (sigs : List Sig) (σ : AState) (live : List Var)
    (cleanup body : Stmt) (err : Bool)
    (hcleanOK : cleanup.cleanupOK = true) (hbodyScalar : body.scalar = true)
    (hcleanCheck : checkStmt sigs σ live cleanup = .ok σ)
    (hbodyCheck : checkStmt sigs σ live body = .ok σ) :
    SRunD sigs σ σ live (if err then .errDeferIn cleanup body else .deferIn cleanup body) := by
  intro c rest hI hres hrest
  let c1 : Config := { c with
    defers := (err, cleanup) :: c.defers
    ks := Task.run body :: Task.endDefer err :: rest }
  have hstep : step sigs (c.withKs
      (Task.run (if err then .errDeferIn cleanup body else .deferIn cleanup body) :: rest)) =
      some (c1.withKs (Task.run body :: Task.endDefer err :: rest)) := by
    cases err with
    | false => simpa [c1, Config.withKs] using step_defer sigs c rest cleanup body false
    | true => simpa [c1, Config.withKs] using step_defer sigs c rest cleanup body true
  have hI0 : SInv σ ((cleanup.vars ++ body.vars) ++ live) c := by
    cases err <;> simpa [Stmt.vars] using hI
  have hIbody0 : SInv σ (body.vars ++ live) c := by
    refine hI0.mono ?_
    intro y hy
    rw [List.mem_append] at hy
    rw [List.mem_append, List.mem_append]
    rcases hy with hb | hl
    · exact Or.inl (Or.inr hb)
    · exact Or.inr hl
  have hIbody1 : SInv σ (body.vars ++ live) c1 := by
    obtain ⟨hk, hn, had, hv, hc, hce, hfr⟩ := hIbody0
    exact ⟨hk, hn, had, hv, hc, hce, hfr⟩
  have hrestBody : ∀ y ∈ (Task.endDefer err :: rest).flatMap Task.vars, y ∈ live := by
    intro y hy
    simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
    rcases hy with hnil | hy2
    · simp at hnil
    · exact hrest y hy2
  obtain ⟨c3, hr3, hI3, he3, hres3, hde3⟩ :=
    run_stmt_s sigs body σ live σ hbodyScalar hbodyCheck c1
      (Task.endDefer err :: rest) hIbody1 (by simpa [c1] using hres) hrestBody
  have hClean : CleanOK σ cleanup := cleanupVars_of_check hcleanOK hcleanCheck
  have hI3clean : SInv σ (cleanup.vars ++ live) c3 :=
    SInv.add_cleanup (s := cleanup) hI3 hClean rfl
  have hdef3 : c3.defers = (err, cleanup) :: c.defers := by rw [hde3]
  let c3base : Config := { c3 with defers := c.defers }
  have hend := step_endDefer sigs c3 rest err cleanup c.defers hdef3
  have hI3base : SInv σ (cleanup.vars ++ live) c3base := by
    obtain ⟨hk, hn, had, hv, hc, hce, hfr⟩ := hI3clean
    exact ⟨hk, hn, had, hv, hc, hce, hfr⟩
  cases err with
  | false =>
    have hend' : step sigs (c3.withKs (Task.endDefer false :: rest)) =
        some (c3base.withKs (Task.run cleanup :: rest)) := by
      simpa [c3base, Config.withKs] using hend
    have hcleanScalar := cleanupOK_scalar hcleanOK
    obtain ⟨c4, hr4, hI4, he4, hres4, hde4⟩ :=
      run_stmt_s sigs cleanup σ live σ hcleanScalar hcleanCheck c3base rest hI3base hres3 hrest
    refine ⟨c4, Reaches.step hstep (Reaches.trans hr3 (Reaches.step hend' hr4)),
      hI4, by rw [he4, he3], hres4, ?_⟩
    rw [hde4]
  | true =>
    have hend' : step sigs (c3.withKs (Task.endDefer true :: rest)) =
        some (c3base.withKs rest) := by
      simpa [c3base, Config.withKs] using hend
    have hI3drop : SInv σ live c3base :=
      hI3base.mono (fun y hy => List.mem_append.mpr (Or.inr hy))
    refine ⟨c3base, Reaches.step hstep (Reaches.trans hr3 (Reaches.single hend')),
      hI3drop, by rw [he3], hres3, rfl⟩

theorem run_scalarDefer (sigs : List Sig) :
    ∀ (s : Stmt) (live : List Var) (σ σ' : AState),
      s.scalarDefer = true → checkStmt sigs σ live s = .ok σ' →
      SRunD sigs σ σ' live s := by
  intro s
  induction s with
  | seq a b iha ihb =>
    intro live σ σ' hsd hc
    simp only [Stmt.scalarDefer, Bool.and_eq_true] at hsd
    obtain ⟨σ1, h1, h2⟩ := seq_inv hc
    exact run_seq_d sigs σ σ1 σ' live a b
      (iha (b.vars ++ live) σ σ1 hsd.1 h1)
      (ihb live σ1 σ' hsd.2 h2)
  | deferIn cleanup body _ _ =>
    intro live σ σ' hsd hc
    simp only [Stmt.scalarDefer, Bool.and_eq_true] at hsd
    obtain ⟨σ1, σ2, hbdy, he1, hclean, he2, hσ'⟩ := deferIn_inv hc
    have hσ1 : σ1 = σ := of_decide_eq_true he1
    subst σ1
    have hσ2 : σ2 = σ := of_decide_eq_true he2
    subst σ2
    subst σ'
    have hrun := run_defer_scalar sigs σ live cleanup body false hsd.1 hsd.2 hclean hbdy
    simpa using hrun
  | errDeferIn cleanup body _ _ =>
    intro live σ σ' hsd hc
    simp only [Stmt.scalarDefer, Bool.and_eq_true] at hsd
    obtain ⟨σ1, σ2, hbdy, he1, hclean, he2, hσ'⟩ := errDeferIn_inv hc
    have hσ1 : σ1 = σ := of_decide_eq_true he1
    subst σ1
    have hσ2 : σ2 = σ := of_decide_eq_true he2
    subst σ2
    subst σ'
    have hrun := run_defer_scalar sigs σ live cleanup body true hsd.1 hsd.2 hclean hbdy
    simpa using hrun
  | skip => intro live σ σ' hsd hc; exact run_plain_scalar sigs .skip live σ σ' hsd hc
  | letIn x init body ihb =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.letIn x init body) live σ σ' hsd hc
  | assign target value =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.assign target value) live σ σ' hsd hc
  | cond test t e iht ihe =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.cond test t e) live σ σ' hsd hc
  | matchEnum x y lt z rt =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.matchEnum x y lt z rt) live σ σ' hsd hc
  | tryEnum x okVar body ihb =>
    intro live σ σ' hsd hc; simp [Stmt.scalarDefer, Stmt.scalar] at hsd
  | whileLoop test body ihb =>
    intro live σ σ' hsd hc; simp [Stmt.scalarDefer, Stmt.scalar] at hsd
  | repeatN n body ihb =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.repeatN n body) live σ σ' hsd hc
  | consume target =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.consume target) live σ σ' hsd hc
  | ret value =>
    intro live σ σ' hsd hc; exact run_plain_scalar sigs (.ret value) live σ σ' hsd hc

theorem scalarDefer_func_runs (sigs : List Sig) (f : Func) (hs : ScalarDeferFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ cF : Config, Reaches sigs f.start.config cF ∧ cF.ks = [] ∧
      (∀ b, cF.mem b = none) ∧ ∃ k, cF.result = some (Val.int k) := by
  obtain ⟨hpar, hloc, hbody, hres⟩ := hs
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, hext, σfin, hex, _⟩ := hc
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  let later : List Var := f.body.vars ++ f.result.vars
  let L0 : List Var := (f.locals.flatMap fun p => p.2.vars) ++ later
  let b00 : Builder := ⟨fun _ => none, 0, []⟩
  have hI00 : SInv [] L0 (b00.cfg []) :=
    ⟨rfl, List.nodup_nil, List.nodup_nil, fun y i a h => by simp [List.lookup] at h,
      fun y _ a v h => by simp [Builder.cfg, List.lookup] at h,
      fun b => by simp [Builder.cfg, b00], fun b _ => rfl⟩
  have hI0 := start_params_s L0 f.params hpar [] [] b00 σ0 hI00 hpf
  rcases hstart : bindStartParams f.params b00 [] with ⟨b0, env0⟩
  rw [hstart] at hI0
  simp only at hI0
  have hc0 : f.start.config =
      (b0.cfg env0).withKs (Task.run f.toStmt :: exitsOf env0) := by
    simp [Func.start, hstart, Builder.cfg, exitsOf, b00, Config.withKs]
  obtain ⟨cK, hrL, hIK, hresK⟩ := run_locals_s sigs later
    (Stmt.seq f.body (Stmt.ret f.result)) (by simp [Stmt.vars, later]) f.locals σ0 σ1 (b0.cfg env0) h1 hloc hI0 rfl
  obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ := run_scalarDefer sigs f.body f.result.vars σ1 σ2 hbody h2 cK
    (Task.run (Stmt.ret f.result) :: exitsOf cK.env) hIK hresK
    (fun y hy => by
      simp only [List.flatMap_cons, List.mem_append] at hy
      rcases hy with hy | hy
      · simpa [Task.vars, Stmt.vars] using hy
      · obtain ⟨t, ht, hyt⟩ := List.mem_flatMap.mp hy
        obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
        simp [Task.vars] at hyt)
  obtain ⟨k, hr3, hI3⟩ := run_ret_s sigs σ2 f.result r c2 (exitsOf cK.env) hres h3 hext
    (by simpa [Expr.vars] using hI2) hres2 (by
      intro y hy
      obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
      obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
      simp [Task.vars] at hyt)
  obtain ⟨cF, hr4, hef, hmem, hresF, hdeF⟩ := exits_run_s sigs σ2 _ hI3 (by simp [Val.refs])
  refine ⟨cF.withKs [], ?_, rfl, hmem, k, by simpa using hresF⟩
  have hx : exitsOf ({ c2 with result := some (Val.int k) }.env) = exitsOf cK.env := by
    simp [he2]
  rw [hx] at hr4
  rw [hc0]
  have hseq := step_run_seq sigs cK (exitsOf cK.env) f.body (Stmt.ret f.result)
  exact Reaches.trans hrL (Reaches.step hseq (Reaches.trans hr2 (Reaches.trans hr3 hr4)))

theorem safety_scalar_defer (sigs : List Sig) (f : Func) (hs : ScalarDeferFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  obtain ⟨c, hr, hk, _, _⟩ := scalarDefer_func_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  revert this
  cases run sigs fuel f.start.config <;> simp

theorem no_leaks_scalar_defer (sigs : List Sig) (f : Func) (hs : ScalarDeferFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
  obtain ⟨c, hr, hk, hm, hres⟩ := scalarDefer_func_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  rw [hd] at this
  simp only at this
  subst this
  exact ⟨hm, hres⟩

theorem execute_ok_scalar_defer (sigs : List Sig) (f : Func) (hs : ScalarDeferFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel := by
  have hext : f.start.external = [] := by
    unfold Func.start
    simp only
    rw [start_external f.params (fun p hp => by rw [hs.1 p hp]; simp [Ty.hasBorrow])]
  obtain ⟨c, hr, hk, _, _⟩ := scalarDefer_func_runs sigs f hs hc
  have hrun := Reaches.run_not_stuck hr hk fuel
  simp only [execute, hext]
  cases hr' : run sigs fuel f.start.config with
  | stuck d => rw [hr'] at hrun; exact absurd hrun (by simp)
  | outOfFuel d => right; rfl
  | finished d =>
    left
    obtain ⟨hm, k, hk'⟩ := no_leaks_scalar_defer sigs f hs hc fuel d hr'
    simp [Config.classify, hk', Config.liveCells, hm, Val.refAddrs, Val.refs, ownedCells]

end MosaicCore
