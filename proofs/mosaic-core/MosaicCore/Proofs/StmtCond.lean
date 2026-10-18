import MosaicCore.Proofs.StmtBasic

namespace MosaicCore

theorem Inv.noRefs {σ : AState} {c : Config} {fl : Cnt} (hI : Inv σ c fl)
    (hres : (c.result.map Val.refs).getD [] = []) : NoRefs c := by
  obtain ⟨env, hE, _, _⟩ := hI
  exact NoRefs.of_env hE hres

theorem Inv.of_join_left {a b σ' : AState} {c : Config} {fl : Cnt} (hI : Inv a c fl)
    (hj : joinStates a b = .ok σ') : Inv σ' c fl := by
  obtain ⟨env, hE, hN, hA⟩ := hI
  have hE' := EnvOK.join hj hE
  exact ⟨env, hE', nodup_of_env hE hE' hN, hA⟩

theorem Inv.of_join_right {a b σ' : AState} {c : Config} {fl : Cnt} (hI : Inv b c fl)
    (hj : joinStates a b = .ok σ') : Inv σ' c fl := by
  obtain ⟨env, hE, hN, hA⟩ := hI
  have hE' := EnvOK.join_right hj hE
  exact ⟨env, hE', nodup_of_env hE hE' hN, hA⟩

theorem run_cond (sigs : List Sig) (σ σ' : AState) (live : List Var) (test : Place)
    (t e : Stmt) (h : checkStmt sigs σ live (.cond test t e) = .ok σ')
    (ht : ∀ a, checkStmt sigs σ live t = .ok a → RunSpec sigs σ a t)
    (he : ∀ b, checkStmt sigs σ live e = .ok b → RunSpec sigs σ b e) :
    RunSpec sigs σ σ' (.cond test t e) := by
  obtain ⟨info, a, b, ha, hav, hty, hta, htb, hj⟩ := cond_inv h
  intro c rest fl hI hres
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  have hR1 : NoRefs (c.withKs rest) := hR.withKs rest
  obtain ⟨r, w, nw, ctx, hres', hrd, hown, hsum, hcell, hhole⟩ :=
    place_slot (c := c.withKs rest) hE hN (fun y => by have := hA.le y; simp at this; omega)
      test info ha hav
  rw [hty] at hown
  obtain ⟨k, rfl⟩ := Owns.int_value hown
  have hacc := accessRef_ok hR1 hres' [] .shared
  have hstep : step sigs (c.withKs (Task.run (.cond test t e) :: rest)) =
      some (c.withKs (Task.run (if k != 0 then t else e) :: rest)) := by
    have hdef : step sigs (c.withKs (Task.run (.cond test t e) :: rest)) =
        (accessRef (c.withKs rest) [] [] .shared test).bind fun r =>
          (c.mem.read r).bind fun v =>
            match v with
            | .int n => some (c.withKs (Task.run (if n != 0 then t else e) :: rest))
            | _ => none := rfl
    rw [hdef, hacc]
    simp only [Option.bind_some]
    have hrd' : c.mem.read r = some (.int k) := hrd
    rw [hrd']
    rfl
  have hI0 : Inv σ c fl := ⟨envC, hE, hN, hA⟩
  by_cases hk : (k != 0) = true
  · obtain ⟨c', hr', hI', he', hres'', hde', hfr'⟩ := ht a hta c rest fl hI0 hres
    refine ⟨c', Reaches.step hstep ?_, hI'.of_join_left hj, he', hres'', hde', hfr'⟩
    simpa [hk] using hr'
  · obtain ⟨c', hr', hI', he', hres'', hde', hfr'⟩ := he b htb c rest fl hI0 hres
    refine ⟨c', Reaches.step hstep ?_, hI'.of_join_right hj, he', hres'', hde', hfr'⟩
    simpa [hk] using hr'

end MosaicCore
