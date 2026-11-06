import MosaicCore.Proofs.ScalarLocals
import MosaicCore.Proofs.StartState

namespace MosaicCore

theorem step_run_ret (sigs : List Sig) (c : Config) (rest : List Task) (e : Expr) (v : Val)
    (hev : evalExpr sigs (c.withKs rest) [] [] e = some ⟨v, c.mem, c.next, []⟩) :
    step sigs (c.withKs (Task.run (.ret e) :: rest)) =
      some ({ c with result := some v }.withKs rest) := by
  have hev' := hev
  simp only [Config.withKs] at hev'
  simp [step, stepStmt, Config.withKs, hev']

theorem run_ret_s (sigs : List Sig) (σ : AState) (e : Expr) (r : Typed) (c : Config)
    (rest : List Task) (hsc : e.scalar = true) (h : checkExpr sigs σ [] [] e = .ok r)
    (hext : r.loans.all Loan.isExternal = true) (hI : SInv σ e.vars c) (hres : c.result = none)
    (hrest : ∀ y, y ∉ rest.flatMap Task.vars) :
    ∃ k, Reaches sigs (c.withKs (Task.run (.ret e) :: rest))
      ({ c with result := some (Val.int k) }.withKs rest) ∧
      SInv σ [] { c with result := some (Val.int k) } := by
  obtain ⟨_, v, hev, hsv⟩ := scalar_eval sigs (c := c.withKs rest) (held := []) (live := [])
    hres [] e r hsc (by simpa using hI.withKs rest)
    (by intro y hy; exact False.elim (hrest y (by simpa using hy))) h
  rcases hsv with ⟨_, k, rfl⟩ | ⟨m, r', _, rfl, hc⟩
  · refine ⟨k, Reaches.single (step_run_ret sigs c rest e _ hev), ?_⟩
    exact ⟨hI.keys, hI.nodup, hI.addrs, hI.vals, fun y hy => by simp at hy, hI.cells, hI.fresh⟩
  · exfalso
    obtain ⟨_, l, hl, _, z, _, hz, _, _, _⟩ := hc (m, r') (by simp)
    have := List.all_eq_true.mp hext l hl
    simp [Loan.isExternal, hz] at this

theorem exits_run_s (sigs : List Sig) :
    ∀ (σ : AState) (c : Config), SInv σ [] c → (c.result.map Val.refs).getD [] = [] →
      ∃ cF : Config, Reaches sigs (c.withKs (exitsOf c.env)) (cF.withKs []) ∧ cF.env = [] ∧
        (∀ b, cF.mem b = none) ∧ cF.result = c.result ∧ cF.defers = c.defers
  | [], c, hI, hres => by
    have hk := hI.keys
    have henv : c.env = [] := by
      cases hc : c.env with
      | nil => rfl
      | cons e rest => rw [hc] at hk; simp at hk
    refine ⟨c, ?_, henv, fun b => ?_, rfl, rfl⟩
    · rw [henv]
      exact Reaches.refl _
    · have := hI.cells b
      rw [henv] at this
      simpa using this
  | (x, i) :: σ0, c, hI, hres => by
    have hk := hI.keys
    cases hc : c.env with
    | nil => rw [hc] at hk; simp at hk
    | cons e env0 =>
      obtain ⟨y, a⟩ := e
      rw [hc] at hk
      simp only [List.map_cons, List.cons.injEq] at hk
      obtain ⟨rfl, _⟩ := hk
      obtain ⟨c', hr, hI', he, hres', hde'⟩ := exit_scope_s sigs c (exitsOf env0) hI hc hres
        (fun y hy => by
          obtain ⟨t, ht, hyt⟩ := List.mem_flatMap.mp hy
          obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
          simp [Task.vars] at hyt)
        (by simp [loansConflict])
      obtain ⟨cF, hr2, he2, hm2, hres2, hde2⟩ := exits_run_s sigs σ0 c' hI'
        (by rw [hres']; exact hres)
      refine ⟨cF, ?_, he2, hm2, by rw [hres2, hres'], by rw [hde2, hde']⟩
      rw [he] at hr2
      exact Reaches.trans hr hr2

theorem start_params_s (L : List Var) :
    ∀ (params : List (Var × Ty)), (∀ p ∈ params, p.2 = Ty.int) →
      ∀ (σ : AState) (env : List (Var × Addr)) (b : Builder) (σ' : AState),
        SInv σ L (b.cfg env) → params.foldlM bindParam σ = .ok σ' →
        SInv σ' L ((bindStartParams params b env).1.cfg (bindStartParams params b env).2)
  | [], _, σ, env, b, σ', hI, h => by
    simp [List.foldlM, pure, Except.pure] at h
    subst h
    exact hI
  | (x, ty) :: rest, hint, σ, env, b, σ', hI, h => by
    simp only [List.foldlM, Except.bind_eq_ok'] at h
    obtain ⟨σ1, hp, hr⟩ := h
    obtain ⟨hnone, rfl⟩ := bindParam_inv hp
    have hty : ty = Ty.int := hint (x, ty) (List.mem_cons_self ..)
    subst hty
    have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
    have hpush : SInv ((x, paramEntry x Ty.int) :: σ) L
        ((b.fresh (Val.int 0) false).2.cfg ((x, b.next) :: env)) := by
      refine hI.push (c := b.cfg env) (c1 := (b.fresh (Val.int 0) false).2.cfg ((x, b.next) :: env))
        hxσ (v := Val.int 0) (paramEntry x Ty.int) rfl rfl rfl rfl
        (Or.inl ⟨rfl, 0, rfl⟩) (fun y hy => Or.inr hy)
    have := start_params_s L rest (fun p hp => hint p (List.mem_cons_of_mem _ hp)) _ _ _ _ hpush hr
    simpa [bindStartParams, buildVal, Builder.fresh_fst] using this

end MosaicCore
