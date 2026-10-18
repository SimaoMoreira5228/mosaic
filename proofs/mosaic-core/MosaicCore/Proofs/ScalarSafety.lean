import MosaicCore.Proofs.ScalarFunc
import MosaicCore.Proofs.Verdict

namespace MosaicCore

theorem scalar_func_runs (sigs : List Sig) (f : Func) (hs : ScalarFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ cF : Config, Reaches sigs f.start.config cF ∧ cF.ks = [] ∧ (∀ b, cF.mem b = none) ∧
      ∃ k, cF.result = some (Val.int k) := by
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
  obtain ⟨c2, hr2, hI2, he2, hres2⟩ := run_stmt_s sigs f.body σ1 f.result.vars σ2 hbody h2 cK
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
  obtain ⟨cF, hr4, hef, hmem, hresF⟩ := exits_run_s sigs σ2 _ hI3 (by simp [Val.refs])
  refine ⟨cF.withKs [], ?_, rfl, hmem, k, by simpa using hresF⟩
  have hx : exitsOf ({ c2 with result := some (Val.int k) }.env) = exitsOf cK.env := by
    simp [he2]
  rw [hx] at hr4
  rw [hc0]
  have hseq := step_run_seq sigs cK (exitsOf cK.env) f.body (Stmt.ret f.result)
  exact Reaches.trans hrL (Reaches.step hseq (Reaches.trans hr2 (Reaches.trans hr3 hr4)))

theorem safety_scalar (sigs : List Sig) (f : Func) (hs : ScalarFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  obtain ⟨c, hr, hk, _, _⟩ := scalar_func_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  revert this
  cases run sigs fuel f.start.config <;> simp

theorem no_leaks_scalar (sigs : List Sig) (f : Func) (hs : ScalarFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) := by
  obtain ⟨c, hr, hk, hm, hres⟩ := scalar_func_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  rw [hd] at this
  simp only at this
  subst this
  exact ⟨hm, hres⟩

theorem execute_ok_scalar (sigs : List Sig) (f : Func) (hs : ScalarFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel := by
  have hext : f.start.external = [] := by
    unfold Func.start
    simp only
    rw [start_external f.params (fun p hp => by rw [hs.1 p hp]; simp [Ty.hasBorrow])]
  obtain ⟨c, hr, hk, _, _⟩ := scalar_func_runs sigs f hs hc
  have hrun := Reaches.run_not_stuck hr hk fuel
  simp only [execute, hext]
  cases hr' : run sigs fuel f.start.config with
  | stuck d => rw [hr'] at hrun; exact absurd hrun (by simp)
  | outOfFuel d => right; rfl
  | finished d =>
    left
    obtain ⟨hm, k, hk'⟩ := no_leaks_scalar sigs f hs hc fuel d hr'
    simp [Config.classify, hk', Config.liveCells, hm, Val.refAddrs, Val.refs, ownedCells,
      Verdict.clean]

end MosaicCore
