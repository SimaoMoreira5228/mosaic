import MosaicCore.Proofs.ScalarTryLocals
import MosaicCore.Proofs.Verdict

namespace MosaicCore

theorem start_params_e (L : List Var) :
    ∀ (params : List (Var × Ty)), (∀ p ∈ params, p.2 = Ty.int) →
      ∀ (σ : AState) (env : List (Var × Addr)) (b : Builder) (σ' : AState),
        SInvE σ L (b.cfg env) →
        (∀ y i, σ.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → False) →
        params.foldlM bindParam σ = .ok σ' →
        SInvE σ' L ((bindStartParams params b env).1.cfg (bindStartParams params b env).2) ∧
          (∀ y i, σ'.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → False)
  | [], _, σ, env, b, σ', hI, hE, h => by
    simp [List.foldlM, pure, Except.pure] at h
    subst h
    exact ⟨hI, hE⟩
  | (x, ty) :: rest, hint, σ, env, b, σ', hI, hE, h => by
    simp only [List.foldlM, Except.bind_eq_ok'] at h
    obtain ⟨σ1, hp, hr⟩ := h
    obtain ⟨hnone, rfl⟩ := bindParam_inv hp
    have hty : ty = Ty.int := hint (x, ty) (List.mem_cons_self ..)
    subst hty
    have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
    have hpush : SInvE ((x, paramEntry x Ty.int) :: σ) L
        ((b.fresh (Val.int 0) false).2.cfg ((x, b.next) :: env)) := by
      refine SInvE.push (c := b.cfg env)
        (c1 := (b.fresh (Val.int 0) false).2.cfg ((x, b.next) :: env))
        (v := Val.int 0) hI hxσ (paramEntry x Ty.int) rfl rfl rfl rfl ?_ (fun y hy => Or.inr hy)
      exact Or.inl ⟨rfl, 0, rfl⟩
    have hE1 : ∀ y i, ((x, paramEntry x Ty.int) :: σ).lookup y = some i →
        i.ty = Ty.enum Ty.int Ty.int → False := by
      intro y i hy htye
      by_cases hyx : y = x
      · subst y
        simp only [List.lookup, beq_self_eq_true, ite_true, Option.some.injEq] at hy
        subst hy
        cases htye
      · rw [lookup_cons_ne x y _ _ hyx] at hy
        exact hE y i hy htye
    obtain ⟨hres, hEout⟩ := start_params_e L rest
      (fun p hp => hint p (List.mem_cons_of_mem _ hp)) _ _ _ _ hpush hE1 hr
    refine ⟨?_, hEout⟩
    simpa [bindStartParams, buildVal, Builder.fresh_fst] using hres

theorem scalar_try_runs (sigs : List Sig) (f : Func) (hs : ScalarTryFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ cF : Config, Reaches sigs f.start.config cF ∧ cF.ks = [] ∧
      (∀ b, cF.mem b = none) ∧
      ((∃ k, cF.result = some (Val.int k)) ∨
        (∃ (tag : Bool) (p : Int), cF.result = some (Val.variant tag (Val.int p)))) := by
  obtain ⟨hpar, hlocSc, hbodySc, hresSc⟩ := hs
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, hext, σfin, hex, _⟩ := hc
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  let E : List Var := localsEnumVars f.locals
  let later : List Var := f.body.vars ++ f.result.vars
  let L0 : List Var := (f.locals.flatMap fun p => p.2.vars) ++ later
  let b00 : Builder := ⟨fun _ => none, 0, []⟩
  have hI00 : SInvE [] L0 (b00.cfg []) :=
    ⟨rfl, List.nodup_nil, List.nodup_nil, fun y i a h => by simp [Builder.cfg, List.lookup] at h,
      fun y _ a v h => by simp [Builder.cfg, List.lookup] at h,
      fun b => by simp [Builder.cfg, b00], fun b _ => rfl⟩
  obtain ⟨hI0, hE0⟩ := start_params_e L0 f.params hpar [] [] b00 σ0 hI00
    (fun y i h => by simp [Builder.cfg, List.lookup] at h) hpf
  rcases hstart : bindStartParams f.params b00 [] with ⟨b0, env0⟩
  rw [hstart] at hI0
  simp only at hI0
  have hc0 : f.start.config =
      (b0.cfg env0).withKs (Task.run f.toStmt :: exitsOf env0) := by
    simp [Func.start, hstart, Builder.cfg, exitsOf, b00, Config.withKs]
  have hto : f.toStmt = f.locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc)
      (Stmt.seq f.body (Stmt.ret f.result)) := rfl
  obtain ⟨cK, hrL, hIK, hdefK, hresK, hdeK, hEK⟩ :=
    run_locals_e sigs later (Stmt.seq f.body (Stmt.ret f.result))
      (by simp [Stmt.vars, later]) f.locals [] σ0 σ1 (b0.cfg env0) h1 hlocSc hI0
      (by simp [Builder.cfg]) (DefersInv.nil σ0)
      (fun y i hy htye => False.elim (hE0 y i hy htye))
  have hresK' : (cK.result.map Val.refs).getD [] = [] := by
    rw [hresK]
    rfl
  have hrestBody : ∀ y ∈ (Task.run (.ret f.result) :: exitsOf cK.env).flatMap Task.vars,
      y ∈ f.result.vars := by
    intro y hy
    simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
    rcases hy with hy | hy
    · simpa [Stmt.vars] using hy
    · obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
      obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
      simp [Task.vars] at hyt
  have hEK' : ∀ y i, σ1.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E := by
    intro y i hy htye
    have := hEK y i hy htye
    simpa [E] using this
  obtain ⟨c2, hout2⟩ := run_stmt_e sigs f.body E σ1 f.result.vars σ2 hbodySc h2 cK
    (Task.run (.ret f.result) :: exitsOf cK.env) hIK hresK' hdefK hrestBody hEK'
  have hseq := step_run_seq sigs cK (exitsOf cK.env) f.body (Stmt.ret f.result)
  rcases hout2 with
    ⟨hr2, hI2, hdef2, he2, hres2, hde2, hE2⟩ |
    ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
  · have hres2' : (c2.result.map Val.refs).getD [] = [] := by
      rw [hres2]
      exact hresK'
    have hrestExits : ∀ y ∈ (exitsOf cK.env).flatMap Task.vars, y ∈ ([] : List Var) := by
      intro y hy
      obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
      obtain ⟨q, _, rfl⟩ := List.mem_map.mp ht
      simp [Task.vars] at hyt
    have hE2' : ∀ y i, σ2.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E := hE2
    have hretOut := run_ret_e sigs f.result r c2 (exitsOf cK.env) hresSc h3 hext hI2
      hres2' hE2' hrestExits
    rcases hretOut with ⟨k, hrRet, hIret⟩ | ⟨tag, pv, hrRet, hIret⟩
    · let cRes : Config := { c2 with result := some (Val.int k) }
      have hIres : SInvE σ2 [] cRes :=
        SInvE.withConfig (c := { c2 with result := some (Val.int k) }.withKs (exitsOf cK.env))
          (c' := cRes) hIret rfl rfl rfl
      have hrRet' : Reaches sigs (c2.withKs (Task.run (.ret f.result) :: exitsOf cK.env))
          (cRes.withKs (exitsOf cK.env)) := by simpa [cRes] using hrRet
      obtain ⟨cF, hrEx, heF, hmemF, hresF, hdeF⟩ := exits_run_e sigs σ2 cRes hIres
        (by simp [cRes, Val.refs])
      have hrEx' : Reaches sigs (cRes.withKs (exitsOf cK.env)) (cF.withKs []) := by
        rw [he2] at hrEx
        exact hrEx
      have hResF' : cF.result = some (Val.int k) := by
        rw [hresF]
      have hreach : Reaches sigs f.start.config (cF.withKs []) := by
        rw [hc0, hto]
        exact Reaches.trans hrL (Reaches.step hseq (Reaches.trans hr2 (Reaches.trans hrRet' hrEx')))
      refine ⟨cF.withKs [], hreach, rfl, by simpa using hmemF, Or.inl ⟨k, by simpa using hResF'⟩⟩
    · let cRes : Config := { c2 with result := some (Val.variant tag (Val.int pv)) }
      have hIres : SInvE σ2 [] cRes :=
        SInvE.withConfig
          (c := { c2 with result := some (Val.variant tag (Val.int pv)) }.withKs (exitsOf cK.env))
          (c' := cRes) hIret rfl rfl rfl
      have hrRet' : Reaches sigs (c2.withKs (Task.run (.ret f.result) :: exitsOf cK.env))
          (cRes.withKs (exitsOf cK.env)) := by simpa [cRes] using hrRet
      obtain ⟨cF, hrEx, heF, hmemF, hresF, hdeF⟩ := exits_run_e sigs σ2 cRes hIres
        (by simp [cRes, Val.refs])
      have hrEx' : Reaches sigs (cRes.withKs (exitsOf cK.env)) (cF.withKs []) := by
        rw [he2] at hrEx
        exact hrEx
      have hResF' : cF.result = some (Val.variant tag (Val.int pv)) := by
        rw [hresF]
      have hreach : Reaches sigs f.start.config (cF.withKs []) := by
        rw [hc0, hto]
        exact Reaches.trans hrL (Reaches.step hseq (Reaches.trans hr2 (Reaches.trans hrRet' hrEx')))
      refine ⟨cF.withKs [], hreach, rfl, by simpa using hmemF,
        Or.inr ⟨tag, pv, by simpa using hResF'⟩⟩
  · have hreach : Reaches sigs f.start.config (c2.withKs []) := by
      rw [hc0, hto]
      exact Reaches.trans hrL (Reaches.step hseq hrP)
    refine ⟨c2.withKs [], hreach, rfl, by simpa using hmemP,
      Or.inr ⟨true, p, by simpa using hresP⟩⟩

theorem safety_scalar_try (sigs : List Sig) (f : Func) (hs : ScalarTryFunc f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  obtain ⟨c, hr, hk, _, _⟩ := scalar_try_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  revert this
  cases run sigs fuel f.start.config <;> simp

theorem no_leaks_scalar_try (sigs : List Sig) (f : Func) (hs : ScalarTryFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧
      ((∃ k, d.result = some (Val.int k)) ∨
        (∃ (tag : Bool) (p : Int), d.result = some (Val.variant tag (Val.int p)))) := by
  obtain ⟨c, hr, hk, hm, hres⟩ := scalar_try_runs sigs f hs hc
  have := Reaches.run_not_stuck hr hk fuel
  rw [hd] at this
  simp only at this
  cases this
  exact ⟨hm, hres⟩

theorem execute_ok_scalar_try (sigs : List Sig) (f : Func) (hs : ScalarTryFunc f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel := by
  have hext : f.start.external = [] := by
    unfold Func.start
    simp only
    rw [start_external f.params (fun p hp => by rw [hs.1 p hp]; simp [Ty.hasBorrow])]
  obtain ⟨c, hr, hk, _, _⟩ := scalar_try_runs sigs f hs hc
  have hrun := Reaches.run_not_stuck hr hk fuel
  simp only [execute, hext]
  cases hr' : run sigs fuel f.start.config with
  | stuck d => rw [hr'] at hrun; exact absurd hrun (by simp)
  | outOfFuel d => right; rfl
  | finished d =>
    left
    obtain ⟨hm, hres⟩ := no_leaks_scalar_try sigs f hs hc fuel d hr'
    rcases hres with ⟨k, hk'⟩ | ⟨tag, p, hk'⟩
    · simp [Config.classify, hk', Config.liveCells, hm, Val.refAddrs, Val.refs, ownedCells]
    · simp [Config.classify, hk', Config.liveCells, hm, Val.refAddrs, Val.refs, ownedCells]

end MosaicCore
